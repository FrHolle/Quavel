package strawberrytag.android.tagging

import android.app.Application
import android.app.PendingIntent
import android.provider.MediaStore
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.data.Artwork
import strawberrytag.android.data.Song
import strawberrytag.android.uiText

/** Eine Datei im Editor: gelesene Werte und die noch nicht gespeicherten Änderungen. */
data class EditEntry(
    val song: Song,
    val original: Map<String, String>,
    val edited: Map<String, String>,
    val cover: ByteArray?,
    val coverChange: CoverChange = CoverChange.Keep,
) {
    fun value(field: String) = edited[field] ?: original[field].orEmpty()
    val changes: Map<String, String> get() = edited.filter { (k, v) -> original[k].orEmpty() != v }
    val isModified: Boolean get() = changes.isNotEmpty() || coverChange != CoverChange.Keep
    val values: Map<String, String> get() = original + edited
}

data class TagEditorState(
    val loading: Boolean = false,
    val entries: List<EditEntry> = emptyList(),
    val canUndo: Boolean = false,
    val canRedo: Boolean = false,
    val saving: Boolean = false,
    val message: UiText? = null,
    /** Die [message] meldet Dateien, die sich nicht speichern ließen, und bleibt bis zur Bestätigung stehen. */
    val saveFailed: Boolean = false,
    /** Vorschau eines Konverters: Datei → geänderte Felder. */
    val preview: List<Pair<String, Map<String, String>>> = emptyList(),
    /** AcoustID-Treffer je Datei (Song-ID), nach einer Erkennung per Fingerabdruck. */
    val acoustId: Map<Long, List<RecordingMatch>> = emptyMap(),
    /** Fortschritt der Erkennung: fertig / gesamt, null wenn keine läuft. */
    val identifying: Pair<Int, Int>? = null,
    val identifyError: UiText? = null,
) {
    val modifiedCount: Int get() = entries.count { it.isModified }

    /** Wert für das Feld-Panel: gleich bei allen Dateien oder `<keep>`. */
    fun shared(field: String): String {
        val distinct = entries.map { it.value(field) }.distinct()
        return when {
            distinct.isEmpty() -> ""
            distinct.size == 1 -> distinct.first()
            else -> Multi.KEEP
        }
    }

    fun isFieldModified(field: String) = entries.any { it.changes.containsKey(field) }
}

/**
 * Tag-Editor für eine oder mehrere Dateien, wie Feld-Panel und Konverter der Desktop-Tag-Tabelle.
 * Alles bleibt rückgängig machbar, bis gespeichert wird.
 */
class TagEditorModel(app: Application) : AndroidViewModel(app) {
    private val _state = MutableStateFlow(TagEditorState())
    val state: StateFlow<TagEditorState> = _state.asStateFlow()

    private val undo = ArrayDeque<List<EditEntry>>()
    private val redo = ArrayDeque<List<EditEntry>>()

    /** Ersatz für Sonderzeichen bei direkt bearbeiteten Dateinamen und Aktionen, gemerkt in den Einstellungen. */
    var filenameCharacters = TagFormat.FilenameCharacters.Similar

    /** Wird nach dem Speichern mit den geschriebenen Titeln aufgerufen. */
    var onSaved: (List<Song>) -> Unit = {}

    fun open(songs: List<Song>) {
        identifyJob?.cancel()
        undo.clear(); redo.clear()
        _state.value = TagEditorState(loading = true)
        viewModelScope.launch {
            val entries = songs.map { song ->
                runCatching { TagIO.read(getApplication(), song) }
                    .map { EditEntry(song, it.values, emptyMap(), it.cover) }
                    .getOrElse { EditEntry(song, fallbackValues(song), emptyMap(), null) }
            }
            _state.value = TagEditorState(entries = entries)
        }
    }

    private fun fallbackValues(s: Song) = mapOf(
        "title" to s.title, "artist" to s.artist, "album" to s.album, "albumartist" to s.albumArtist,
        "track" to s.track.takeIf { it > 0 }?.toString().orEmpty(), "disc" to s.disc.takeIf { it > 0 }?.toString().orEmpty(),
        "year" to s.year.takeIf { it > 0 }?.toString().orEmpty(), "genre" to s.genre, "composer" to s.composer,
        TagFields.FILENAME to s.fileBaseName,
    )

    private fun change(transform: (List<EditEntry>) -> List<EditEntry>) {
        val before = _state.value.entries
        val after = transform(before)
        if (after == before) return
        undo.addLast(before); redo.clear()
        if (undo.size > 100) undo.removeFirst()
        _state.update { it.copy(entries = after, canUndo = true, canRedo = false, preview = emptyList()) }
    }

    fun undo() {
        val prev = undo.removeLastOrNull() ?: return
        redo.addLast(_state.value.entries)
        _state.update { it.copy(entries = prev, canUndo = undo.isNotEmpty(), canRedo = true) }
    }

    fun redo() {
        val next = redo.removeLastOrNull() ?: return
        undo.addLast(_state.value.entries)
        _state.update { it.copy(entries = next, canUndo = true, canRedo = redo.isNotEmpty()) }
    }

    /** Feld-Panel: `<keep>` lässt die Werte, `<blank>` leert das Feld. */
    fun setField(field: String, value: String) {
        if (value == Multi.KEEP) return
        val v = if (value == Multi.BLANK) "" else value
        change { list -> list.map { e -> if (e.value(field) == v) e else e.copy(edited = e.edited + (field to v)) } }
    }

    fun setCover(choice: CoverChoice) = change { list ->
        list.map { e ->
            when (val c = choice.changeFor(e.song.isM4a)) {
                is CoverChange.Set -> e.copy(cover = c.data, coverChange = c)
                else -> e
            }
        }
    }
    fun removeCover() = change { list -> list.map { it.copy(cover = null, coverChange = CoverChange.Remove) } }

    private fun applyPerEntry(compute: (EditEntry) -> Map<String, String>?) =
        change { list -> list.map { e -> compute(e)?.let { e.copy(edited = e.edited + it) } ?: e } }

    private fun previewPerEntry(compute: (EditEntry) -> Map<String, String>?) {
        val p = _state.value.entries.map { e ->
            val c = compute(e)?.filter { (k, v) -> e.value(k) != v }.orEmpty()
            e.song.displayName to c
        }
        _state.update { it.copy(preview = p) }
    }

    // Konverter: Dateiname → Tag (Alt+1 am Desktop).
    private fun filenameToTag(pattern: String): (EditEntry) -> Map<String, String>? = { e ->
        val path = e.song.relativePath + e.value(TagFields.FILENAME) + "." + e.song.fileExtension
        TagFormat.parseFilename(pattern, path)?.filterKeys { it in TagFields.editable && it != TagFields.FILENAME }
    }

    // Konverter: Tag → Dateiname (Alt+2).
    private fun tagToFilename(format: String, characters: TagFormat.FilenameCharacters): (EditEntry) -> Map<String, String>? = { e ->
        // Fehlt ein Feld des Formats, wird die Datei nicht umbenannt (sonst entstehen Namen wie "-  -").
        val missing = TagFormat.placeholders(format).any { it != TagFormat.DUMMY && TagFields.formatValue(it, e.values).isNullOrBlank() }
        val name = TagFormat.sanitizeFilename(TagFormat.format(format) { TagFields.formatValue(it, e.values) }, characters)
        if (missing || name.none { it.isLetterOrDigit() }) null else mapOf(TagFields.FILENAME to name)
    }

    // Konverter: Tag → Tag (Alt+3).
    private fun tagToTag(target: String, format: String): (EditEntry) -> Map<String, String>? = { e ->
        mapOf(target to TagFormat.format(format) { TagFields.formatValue(it, e.values) })
    }

    fun previewFilenameToTag(p: String) = previewPerEntry(filenameToTag(p))
    fun applyFilenameToTag(p: String) = applyPerEntry(filenameToTag(p))
    fun previewTagToFilename(f: String, c: TagFormat.FilenameCharacters) = previewPerEntry(tagToFilename(f, c))
    fun applyTagToFilename(f: String, c: TagFormat.FilenameCharacters) = applyPerEntry(tagToFilename(f, c))
    fun previewTagToTag(t: String, f: String) = previewPerEntry(tagToTag(t, f))
    fun applyTagToTag(t: String, f: String) = applyPerEntry(tagToTag(t, f))
    fun clearPreview() = _state.update { it.copy(preview = emptyList()) }

    fun previewGroup(group: TagActions.Group) = previewPerEntry { TagActions.apply(group.actions, it.values, filenameCharacters) }
    fun runGroup(group: TagActions.Group) = applyPerEntry { TagActions.apply(group.actions, it.values, filenameCharacters) }

    private var identifyJob: Job? = null

    /**
     * Berechnet für alle Dateien den Fingerabdruck und fragt AcoustID, wie die Desktop-Funktion
     * „Tags automatisch vervollständigen“. Gesendet werden nur Fingerabdruck und Länge.
     */
    fun identify(apiKey: String) {
        if (identifyJob?.isActive == true) return
        val entries = _state.value.entries
        _state.update { it.copy(identifying = 0 to entries.size, identifyError = null) }
        identifyJob = viewModelScope.launch {
            val found = HashMap(_state.value.acoustId)
            var error: UiText? = null
            for ((i, e) in entries.withIndex()) {
                if (!found.containsKey(e.song.id)) {
                    try {
                        val fp = Fingerprinter.compute(getApplication(), e.song.uri, e.song.durationMs)
                        found[e.song.id] = if (fp == null) emptyList() else AcoustId.lookup(apiKey, fp)
                    } catch (c: CancellationException) {
                        throw c
                    } catch (t: Throwable) {
                        error = t.uiText()
                        // Ein falscher Schlüssel oder fehlendes Netz trifft alle weiteren Dateien genauso;
                        // eine Datei, die sich nicht dekodieren lässt, nur sich selbst.
                        if (t is java.io.IOException || t is AcoustIdException) break
                    }
                }
                _state.update { it.copy(acoustId = HashMap(found), identifying = (i + 1) to entries.size) }
            }
            _state.update { it.copy(identifying = null, identifyError = error) }
        }
    }

    fun cancelIdentify() {
        identifyJob?.cancel()
        _state.update { it.copy(identifying = null) }
    }

    private fun fileInfos(entries: List<EditEntry>) = entries.map { e ->
        TrackMatcher.FileInfo(
            title = e.value("title"),
            track = e.value("track").substringBefore('/').trim().toIntOrNull(),
            disc = e.value("disc").substringBefore('/').trim().toIntOrNull(),
            durationMs = e.song.durationMs,
            acoustId = _state.value.acoustId[e.song.id].orEmpty(),
            fileName = e.value(TagFields.FILENAME),
        )
    }

    /** Vorschau der Zuordnung: Index der Datei → Titel. [forced] legt Dateien fest (z. B. ein gewähltes Lied). */
    fun planRelease(detail: MbReleaseDetail, forced: Map<Int, MbTrack> = emptyMap()): Map<Int, MbTrack> {
        val entries = _state.value.entries
        if (forced.isEmpty()) return TrackMatcher.assign(fileInfos(entries), detail)
        val rest = entries.indices.filter { it !in forced }
        val freeTracks = detail.tracks.filter { t -> forced.values.none { it.disc == t.disc && it.position == t.position } }
        val auto = TrackMatcher.assign(rest.map { fileInfos(entries)[it] }, detail.copy(tracks = freeTracks))
        return forced + auto.mapKeys { rest[it.key] }
    }

    /**
     * Übernimmt eine MusicBrainz-Release mit der Zuordnung aus [planRelease]: Fingerabdruck, Länge,
     * Titel und Titelnummer statt nur Nummer oder Reihenfolge. [fields] sind die zu übernehmenden Felder.
     */
    fun applyRelease(detail: MbReleaseDetail, fields: Set<String>, cover: ByteArray?, plan: Map<Int, MbTrack> = planRelease(detail)) {
        val year = detail.release.date.take(4)
        change { list ->
            list.mapIndexed { i, e ->
                val track = plan[i] ?: return@mapIndexed e
                val v = buildMap {
                    put("title", track.title)
                    put("artist", track.artist)
                    put("album", detail.release.title)
                    put("albumartist", detail.release.artist)
                    put("track", track.position.toString())
                    if (detail.discCount > 1) put("disc", track.disc.toString())
                    if (year.isNotBlank()) put("year", year)
                }.filterKeys { it in fields }
                val withCover = if (cover != null) e.copy(cover = cover, coverChange = CoverChange.Set(cover, "image/jpeg")) else e
                withCover.copy(edited = withCover.edited + v)
            }
        }
    }

    /** Dateien, für die Android eine Schreibfreigabe braucht. */
    fun writeRequest(): PendingIntent? {
        val uris = _state.value.entries.filter { it.isModified }.map { it.song.uri }
        if (uris.isEmpty()) return null
        return MediaStore.createWriteRequest(getApplication<Application>().contentResolver, uris)
    }

    /** Nach erteilter Freigabe: nur geänderte Felder schreiben. */
    fun save() {
        val modified = _state.value.entries.filter { it.isModified }
        if (modified.isEmpty()) return
        _state.update { it.copy(saving = true) }
        viewModelScope.launch {
            val failed = ArrayList<UiText>()
            val saved = ArrayList<Song>()
            for (e in modified) {
                runCatching { TagIO.write(getApplication(), e.song, e.changes, e.coverChange, filenameCharacters) }
                    .onSuccess { saved += e.song; Artwork.invalidate(e.song.uri) }
                    .onFailure { failed += UiText.Res(R.string.file_error, e.song.displayName, it.uiText()) }
            }
            _state.update { s ->
                s.copy(
                    saving = false,
                    entries = s.entries.map { e ->
                        if (saved.any { it.id == e.song.id }) e.copy(original = e.values, edited = emptyMap(), coverChange = CoverChange.Keep) else e
                    },
                    canUndo = false, canRedo = false,
                    saveFailed = failed.isNotEmpty(),
                    message = if (failed.isEmpty()) UiText.Count(R.plurals.files_saved, saved.size) else UiText.Lines(listOf(UiText.Res(R.string.save_errors)) + failed),
                )
            }
            undo.clear(); redo.clear()
            onSaved(saved)
        }
    }

    fun consumeMessage() = _state.update { it.copy(message = null) }
}
