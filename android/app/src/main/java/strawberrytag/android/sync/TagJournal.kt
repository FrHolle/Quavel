package strawberrytag.android.sync

import java.io.File
import java.util.concurrent.atomic.AtomicLong
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.asSharedFlow
import strawberrytag.android.lyrics.Lrc
import strawberrytag.android.resume.WorkInput

/** Macht aus den Feldern des Tag-Editors die des Sync-Formats (docs/sync-tags-format-v1.md, „Fields“). */
object TagSyncFields {
    /** [values] wie aus der Datei gelesen, [fileName] ohne Endung. Felder, die das Format der Datei nicht verlässlich kennt, fehlen. */
    fun of(values: Map<String, List<String>>?, fileName: String?): Map<String, List<String>> = buildMap {
        if (values != null) {
            for (field in PLAIN) values[field]?.let { put(field, TagFieldValue.normalize(field, it)) }
            put("position", TagFieldValue.normalize("position", listOf(values["track"]?.firstOrNull().orEmpty(), values["disc"]?.firstOrNull().orEmpty())))
            // In der Datei ist es ein Feld für beide Arten von Text.
            val lyrics = values["lyrics"].orEmpty().firstOrNull().orEmpty()
            val synced = Lrc.isSynced(lyrics)
            put("lyrics", TagFieldValue.normalize("lyrics", listOf(if (synced) "" else lyrics)))
            put("synced_lyrics", TagFieldValue.normalize("synced_lyrics", listOf(if (synced) lyrics else "")))
        }
        fileName?.let { put("filename", TagFieldValue.normalize("filename", listOf(it))) }
    }

    /** Die geänderten Felder: bisheriger Wert (null, wenn nicht lesbar) und neuer. [touched] sind die Felder des Editors, die geschrieben wurden. */
    fun changes(before: Map<String, List<String>>, after: Map<String, List<String>>, touched: Set<String>): Map<String, Pair<List<String>?, List<String>>> = buildMap {
        for (field in touched.flatMapTo(LinkedHashSet(), ::syncFields)) {
            val new = after[field] ?: continue
            if (new == before[field]) continue
            // Der neue Text hat den der anderen Art nur verdrängt, weil die Datei bloß ein Feld hat. Gelöscht hat ihn niemand.
            val other = when (field) { "lyrics" -> "synced_lyrics"; "synced_lyrics" -> "lyrics"; else -> null }
            if (new.isEmpty() && other != null && !after[other].isNullOrEmpty()) continue
            put(field, before[field] to new)
        }
    }

    /** Die Felder des Editors, die [value] statt [here] in die Datei schreiben; mehrere Werte je Feld getrennt. */
    fun toEditor(field: String, here: List<String>, value: List<String>): Map<String, List<String>> = when (field) {
        "position" -> buildMap {
            for ((i, name) in listOf("track", "disc").withIndex()) {
                val new = value.getOrNull(i).orEmpty()
                if (new != here.getOrNull(i).orEmpty()) put(name, listOf(new).filter { it.isNotEmpty() })
            }
        }
        "synced_lyrics" -> mapOf("lyrics" to value)
        else -> mapOf(field to value)
    }

    private fun syncFields(field: String) = when (field) {
        "track", "disc" -> listOf("position")
        "lyrics" -> listOf("lyrics", "synced_lyrics")
        else -> listOf(field)
    }

    private val PLAIN = listOf("title", "artist", "album", "albumartist", "year", "genre", "composer", "performer", "grouping", "comment")
}

/**
 * Hält jede Tag-Änderung fest, bevor die Datei geschrieben wird, je Änderung in einer kleinen Datei in [dir]. So geht nichts verloren, wenn
 * die App dabei beendet wird oder die Bibliothek noch nicht eingelesen ist. [TagChangeStore.absorb] holt die Einträge ab.
 * Ein Fehler hier stört das Speichern der Tags nie.
 */
class TagJournal(private val dir: File) {

    data class Entry(
        /** ID im MediaStore. */
        val collectionId: Long,
        /** Schlüssel und Dateien vor und nach der Änderung, auch wenn die Bibliothek den Zwischenstand nie gesehen hat. */
        val keys: List<String>,
        val files: List<String>,
        val touched: Set<String>,
        val before: Map<String, List<String>>,
        val after: Map<String, List<String>>,
        /** `set`, `removed` oder null. */
        val cover: String?,
        /** false: Ob die Datei geschrieben wurde, ist offen. */
        val done: Boolean,
    )

    private val _added = MutableSharedFlow<Unit>(extraBufferCapacity = 1)
    /** Eine Änderung ist fertig. */
    val added: SharedFlow<Unit> = _added.asSharedFlow()

    private val active = HashSet<String>()
    private val last = AtomicLong()

    /** Fertige und abgebrochene Einträge, die ältesten zuerst; ohne die, deren Datei gerade geschrieben wird. */
    @Synchronized fun entries(): List<Pair<String, Entry>> = dir.list().orEmpty().filter { it.endsWith(EXTENSION) && it !in active }.sorted().mapNotNull { name ->
        val file = File(dir, name)
        val entry = runCatching { SyncJson.parseObject(file.readText())?.let(::fromMap) }.getOrNull()
        // Beim Schreiben des Eintrags unterbrochen: Die Musikdatei war da noch unverändert.
        if (entry == null) file.delete()
        entry?.let { name to it }
    }

    fun remove(name: String) {
        File(dir, name).delete()
    }

    fun ageMs(name: String, nowMs: Long) = nowMs - File(dir, name).lastModified()

    /** [changes] und [input] sind die Felder des Editors und der Titel, wie er vor der Änderung ist. */
    fun begin(collectionId: Long, input: WorkInput, changes: Map<String, String>, cover: String?) = Recording(collectionId, input, changes, cover)

    inner class Recording internal constructor(private val collectionId: Long, private val input: WorkInput, private val changes: Map<String, String>, private val cover: String?) {
        // Die Uhr kann zurückgestellt werden, die Reihenfolge muss trotzdem stimmen.
        private val name = "%015d".format(last.updateAndGet { maxOf(it + 1, System.currentTimeMillis()) }) + EXTENSION
        private val oldName = input.fileName.substringBeforeLast('.')
        private var before: Map<String, List<String>>? = null
        private var after: Map<String, List<String>>? = null
        private var written = false
        private var newName = oldName

        /** Vor dem Schreiben der Tags: wie sie in der Datei stehen und stehen werden, null, wenn nicht lesbar. */
        fun planTags(before: Map<String, List<String>>?, after: Map<String, List<String>>?) {
            this.before = before
            this.after = after
            save(done = false, after, newName)
        }

        fun tagsWritten() {
            written = true
        }

        /** Vor dem Umbenennen. */
        fun planName(name: String) = save(done = false, if (written) after else before, name)

        /** Der Name, den die Datei jetzt wirklich hat. */
        fun renamed(name: String) {
            newName = name
        }

        /** Auch nach einem Fehler: Es zählt, was bis dahin geschrieben ist. */
        fun finish() {
            save(done = true, if (written) after else before, newName)
            synchronized(this@TagJournal) { active -= name }
            _added.tryEmit(Unit)
        }

        private fun save(done: Boolean, values: Map<String, List<String>>?, fileName: String) {
            val new = input.copy(
                title = changes["title"] ?: input.title, artist = changes["artist"] ?: input.artist, album = changes["album"] ?: input.album,
                albumArtist = changes["albumartist"] ?: input.albumArtist, genre = changes["genre"] ?: input.genre,
                track = changes["track"]?.let(::number) ?: input.track, disc = changes["disc"]?.let(::number) ?: input.disc,
            ).takeIf { written || !done } ?: input
            val renamed = new.copy(fileName = input.fileName.replaceRange(0, oldName.length, fileName))
            val ref = SongRef.of(renamed).withEarlier(SongRef.of(input).keys, SongRef.of(input).files)
            val entry = Entry(
                collectionId, ref.keys, ref.files, changes.keys, TagSyncFields.of(before, oldName), TagSyncFields.of(values, fileName),
                cover.takeIf { written || !done }, done,
            )
            runCatching {
                synchronized(this@TagJournal) {
                    if (done && entry.cover == null && TagSyncFields.changes(entry.before, entry.after, entry.touched).isEmpty()) {
                        remove(name)
                        return
                    }
                    active += name
                    dir.mkdirs()
                    // Erst daneben, dann umbenennen: nie ein halber Eintrag an Stelle eines ganzen.
                    val temp = File(dir, "$name.tmp")
                    temp.writeText(SyncJson.write(toMap(entry)))
                    temp.renameTo(File(dir, name))
                }
            }
        }

        private fun number(text: String) = text.substringBefore('/').trim().toIntOrNull()?.coerceAtLeast(0) ?: 0
    }

    private fun toMap(entry: Entry): Map<String, Any?> = linkedMapOf(
        "collection_id" to entry.collectionId, "k" to entry.keys, "f" to entry.files, "touched" to entry.touched, "before" to entry.before,
        "after" to entry.after, "cover" to entry.cover.orEmpty(), "done" to entry.done,
    )

    private fun fromMap(map: Map<String, Any?>) = Entry(
        map["collection_id"] as Long, strings(map["k"]), strings(map["f"]), strings(map["touched"]).toSet(), values(map["before"]), values(map["after"]),
        (map["cover"] as String).ifEmpty { null }, map["done"] as Boolean,
    )

    private fun strings(value: Any?) = (value as List<*>).map { it as String }
    private fun values(value: Any?) = (value as Map<*, *>).entries.associate { (it.key as String) to strings(it.value) }

    private companion object {
        const val EXTENSION = ".json"
    }
}
