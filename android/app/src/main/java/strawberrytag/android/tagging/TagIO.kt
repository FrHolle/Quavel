package strawberrytag.android.tagging

import android.content.ContentValues
import android.content.Context
import android.media.MediaScannerConnection
import android.os.Environment
import android.provider.MediaStore
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.jaudiotagger.audio.AudioFileIO
import org.jaudiotagger.audio.flac.metadatablock.MetadataBlockDataPicture
import org.jaudiotagger.audio.wav.WavOptions
import org.jaudiotagger.audio.wav.WavSaveOptions
import org.jaudiotagger.tag.FieldKey
import org.jaudiotagger.tag.Tag
import org.jaudiotagger.tag.TagField
import org.jaudiotagger.tag.TagOptionSingleton
import org.jaudiotagger.tag.flac.FlacTag
import org.jaudiotagger.tag.id3.AbstractID3v2Frame
import org.jaudiotagger.tag.id3.AbstractID3v2Tag
import org.jaudiotagger.tag.id3.framebody.FrameBodySYLT
import org.jaudiotagger.tag.images.ArtworkFactory
import org.jaudiotagger.tag.vorbiscomment.VorbisCommentFieldKey
import org.jaudiotagger.tag.vorbiscomment.VorbisCommentTag
import org.jaudiotagger.tag.wav.WavTag
import strawberrytag.android.R
import strawberrytag.android.TextException
import strawberrytag.android.data.ImageData
import strawberrytag.android.data.Song
import strawberrytag.android.lyrics.Lrc
import strawberrytag.android.lyrics.SyncedFrame
import strawberrytag.android.resume.toWorkInput
import strawberrytag.android.sync.TagJournal
import strawberrytag.android.sync.TagSyncFields
import java.io.File
import java.io.OutputStream
import java.util.Base64
import java.util.logging.Level
import java.util.logging.Logger

/** Die gelesenen Tags einer Datei. */
data class FileTags(
    val values: Map<String, String>,
    val cover: ByteArray?,
    val coverMime: String?,
    /** Synchronisierter Songtext als LRC, wenn er in einem eigenen Feld steht. */
    val syncedLyrics: String = "",
    /** Felder mit mehreren Werten; [values] enthält nur den ersten. */
    val multiple: Set<String> = emptySet(),
)

/** Beim Übernehmen vom Sync: was jetzt in der Datei stehen muss und was danach. Sonst wird sie nicht angefasst. */
class TagCheck(private val here: Map<String, List<String>>, private val value: Map<String, List<String>>) {
    fun before(values: Map<String, List<String>>) {
        if (here.any { (field, expected) -> field != TagFields.FILENAME && values[field] != expected }) throw TextException(R.string.tag_changes_outdated)
    }

    /** Nicht jedes Format kann jeden Wert aufnehmen. */
    fun after(values: Map<String, List<String>>) {
        if (value.any { (field, expected) -> field != TagFields.FILENAME && values[field] != expected }) throw TextException(R.string.tag_changes_not_storable)
    }

    fun name(name: String) {
        if (value[TagFields.FILENAME]?.let { it != listOf(name) } == true) throw TextException(R.string.tag_changes_not_storable)
    }
}

/**
 * Lesen und Schreiben von Tags über jaudiotagger, bei Opus über [OpusTags].
 *
 * Android gibt keinen direkten Dateizugriff auf fremde Musik; daher wird die Datei in den App-Cache kopiert,
 * dort bearbeitet und über den ContentResolver zurückgeschrieben. Nur geänderte Felder werden angefasst,
 * alle übrigen Tags (auch eingebettete Cover und synchronisierte Lyrics) bleiben erhalten.
 */
object TagIO {
    private val keys = mapOf(
        "title" to FieldKey.TITLE,
        "artist" to FieldKey.ARTIST,
        "album" to FieldKey.ALBUM,
        "albumartist" to FieldKey.ALBUM_ARTIST,
        "track" to FieldKey.TRACK,
        "disc" to FieldKey.DISC_NO,
        "year" to FieldKey.YEAR,
        "genre" to FieldKey.GENRE,
        "composer" to FieldKey.COMPOSER,
        "performer" to FieldKey.PERFORMER,
        "grouping" to FieldKey.GROUPING,
        "comment" to FieldKey.COMMENT,
        "lyrics" to FieldKey.LYRICS,
    )

    /** Hält Änderungen für die anderen Geräte fest; null, wenn Tags nicht abgeglichen werden. */
    @Volatile var journal: TagJournal? = null

    /** Bildtyp „Vorderseite“ in ID3 und FLAC. */
    private const val FRONT_COVER = 3

    init {
        TagOptionSingleton.getInstance().isAndroid = true
        // WAV: Das ID3-Tag kennt alle Felder, der ältere INFO-Block nicht; ein vorhandener wird mitgeführt.
        TagOptionSingleton.getInstance().wavOptions = WavOptions.READ_ID3_ONLY_AND_SYNC
        TagOptionSingleton.getInstance().wavSaveOptions = WavSaveOptions.SAVE_EXISTING_AND_ACTIVE_AND_SYNC
        Logger.getLogger("org.jaudiotagger").level = Level.WARNING
    }

    private fun workFile(context: Context, song: Song, prefix: String = ""): File {
        val dir = File(context.cacheDir, "tagwork").apply { mkdirs() }
        // Nur Buchstaben und Ziffern: Der Name kommt aus dem MediaStore und landet in einem Pfad.
        val ext = song.fileExtension.filter { it.isLetterOrDigit() }.take(8).ifBlank { "mp3" }
        return File(dir, "$prefix${song.id}.$ext")
    }

    private fun copyToCache(context: Context, song: Song, prefix: String = ""): File {
        val file = workFile(context, song, prefix)
        context.contentResolver.openInputStream(song.uri).use { input ->
            if (input == null) throw TextException(R.string.file_unreadable, song.displayName)
            file.outputStream().use { input.copyTo(it) }
        }
        return file
    }

    suspend fun read(context: Context, song: Song): FileTags = withContext(Dispatchers.IO) {
        val file = copyToCache(context, song)
        try {
            val tags = readFile(file)
            val multiple = runCatching { readValues(file) }.getOrNull().orEmpty().filterValues { it.size > 1 }.keys
            tags.copy(values = tags.values + (TagFields.FILENAME to song.fileBaseName), multiple = multiple)
        } finally {
            file.delete()
        }
    }

    /** Die Tags der Arbeitskopie, ohne Dateinamen. */
    internal fun readFile(file: File): FileTags {
        if (OpusTags.isOpus(file)) {
            val tags = file.inputStream().use { TagReader.read(it.channel, mp3 = false) }.orEmpty()
            val cover = runCatching { OpusTags.cover(file) }.getOrNull()
            return FileTags(keys.mapValues { tags[it.key].orEmpty() }, cover?.first, cover?.second)
        }
        if (MidiFile.isMidi(file)) {
            val tags = file.inputStream().use { TagReader.read(it.channel, mp3 = false) }.orEmpty()
            return FileTags(keys.mapValues { tags[it.key].orEmpty() }, null, null)
        }
        val tag = AudioFileIO.read(file).tag
        val info = if (tag is WavTag && !tag.isExistingId3Tag) readInfo(file) else emptyMap()
        val values = keys.mapValues { (name, key) -> info[name] ?: tag?.let { runCatching { it.getFirst(key) }.getOrNull() }.orEmpty() }
        val art = tag?.firstArtwork
        return FileTags(values, art?.binaryData, art?.mimeType, tag?.let { runCatching { syncedLyrics(it) }.getOrNull() }.orEmpty())
    }

    /**
     * Alle Werte je Feld, für den Abgleich mit anderen Geräten. Mitwirkende fehlen bei ID3 und MP4, weil der Desktop sie dort in einem
     * anderen Feld oder gar nicht liest.
     */
    internal fun readValues(file: File): Map<String, List<String>> {
        if (OpusTags.isOpus(file)) return OpusTags.values(file)
        if (MidiFile.isMidi(file)) return emptyMap()
        val tag = AudioFileIO.read(file).tag
        val info = if (tag is WavTag && !tag.isExistingId3Tag) readInfo(file) else emptyMap()
        val fields = if (tag is FlacTag || tag is VorbisCommentTag) keys else keys - "performer"
        return fields.mapValues { (name, key) ->
            info[name]?.let(::listOf) ?: tag?.let { runCatching { it.getAll(key) }.getOrNull() }.orEmpty().filter { it.isNotBlank() }
        }
    }

    /** Die Datei über ihren Pfad; der MediaStore gibt Apps mit Zugriff auf die Musik auch diesen Weg zum Lesen frei. */
    fun path(song: Song) = File(Environment.getExternalStorageDirectory(), song.relativePath + song.displayName)

    /** Die Werte für den Abgleich, mit Dateinamen; null, wenn die Datei nicht lesbar ist oder keine Tags haben kann. */
    fun syncValues(context: Context, song: Song): Map<String, List<String>>? {
        // Ohne Kopie, denn für die Vorschau werden viele Dateien gelesen. Auf Speicherkarten geht das nicht immer.
        val current = song.copy(displayName = currentName(context, song) ?: return null)
        val values = path(current).takeIf { it.canRead() }?.let { runCatching { readValues(it) }.getOrNull() } ?: runCatching {
            val file = copyToCache(context, song, "sync-${System.nanoTime()}-")
            try { readValues(file) } finally { file.delete() }
        }.getOrNull()
        return values?.takeIf { it.isNotEmpty() }?.let { TagSyncFields.of(it, current.fileBaseName) }
    }

    /** Übernimmt Werte eines anderen Geräts; die Bibliothek kennt den Namen der Datei nach dem letzten Umbenennen vielleicht noch nicht. */
    suspend fun writeChecked(context: Context, song: Song, fields: Map<String, List<String>>, check: TagCheck) {
        val current = song.copy(displayName = withContext(Dispatchers.IO) { currentName(context, song) } ?: song.displayName)
        val name = fields[TagFields.FILENAME]?.singleOrNull()
        write(context, current, if (name == null) emptyMap() else mapOf(TagFields.FILENAME to name), lists = fields - TagFields.FILENAME, check = check)
    }

    /** Angaben einer WAV-Datei, die noch kein ID3-Tag hat. */
    private fun readInfo(file: File) = file.inputStream().use { TagReader.read(it.channel, mp3 = false) }.orEmpty()

    /** Bei ID3 das Feld SYLT, nur mit Zeiten in Millisekunden. */
    private fun syncedLyrics(tag: Tag): String {
        val frames = (tag as? AbstractID3v2Tag)?.getFrame("SYLT").orEmpty()
        return frames.firstNotNullOfOrNull { field ->
            val body = (field as? AbstractID3v2Frame)?.body as? FrameBodySYLT
            body?.takeIf { it.timeStampFormat == 2 }?.let { SyncedFrame.toLrc(it.lyrics, it.textEncoding.toInt()) }?.takeIf(Lrc::isSynced)
        }.orEmpty()
    }

    /** Ändert die Tags der Arbeitskopie. Bilddaten werden nie neu kodiert, weder vorhandene noch neue. */
    internal fun writeFile(file: File, tagChanges: Map<String, String>, cover: CoverChange, lists: Map<String, List<String>> = emptyMap()) {
        if (MidiFile.isMidi(file)) throw TextException(R.string.midi_no_tags)
        if (OpusTags.isOpus(file)) return OpusTags.write(file, tagChanges, cover, lists)
        val audio = AudioFileIO.read(file)
        val tag = audio.tagOrCreateAndSetDefault
        if (tag is WavTag && !tag.isExistingId3Tag) {
            for ((field, value) in readInfo(file)) keys[field]?.let { tag.setField(it, value) }
        }
        for ((field, value) in tagChanges) {
            val key = keys.getValue(field)
            if (value.isBlank()) tag.deleteField(key) else tag.setField(key, value)
        }
        for ((field, values) in lists) {
            val key = keys.getValue(field)
            tag.deleteField(key)
            values.forEachIndexed { i, value -> if (i == 0) tag.setField(key, value) else tag.addField(key, value) }
        }
        when (cover) {
            CoverChange.Keep -> Unit
            CoverChange.Remove -> tag.deleteArtworkField()
            is CoverChange.Set -> {
                tag.deleteArtworkField()
                tag.setField(coverField(tag, cover))
            }
        }
        audio.commit()
    }

    private fun coverField(tag: Tag, cover: CoverChange.Set): TagField {
        // Für FLAC und Vorbis das Feld direkt anlegen, ohne das Bild zu dekodieren.
        if (tag is FlacTag || tag is VorbisCommentTag) {
            val (width, height) = runCatching { ImageData.bounds(cover.data) }.getOrNull() ?: (0 to 0)
            val picture = MetadataBlockDataPicture(cover.data, FRONT_COVER, cover.mime, "", width, height, 0, 0)
            if (tag is FlacTag) return picture
            return (tag as VorbisCommentTag).createField(VorbisCommentFieldKey.METADATA_BLOCK_PICTURE, Base64.getEncoder().encodeToString(picture.rawContent))
        }
        val art = ArtworkFactory.getNew().apply {
            binaryData = cover.data
            mimeType = cover.mime
            pictureType = FRONT_COVER
        }
        return tag.createField(art)
    }

    /** Ersetzt den Inhalt der Musikdatei durch [file]. Bricht das ab, etwa bei vollem Speicher, kommt [original] zurück, sonst wäre sie danach unvollständig. */
    internal fun replaceContent(file: File, original: File, open: () -> OutputStream) {
        fun write(source: File) = open().use { out -> source.inputStream().use { it.copyTo(out) } }
        try {
            write(file)
        } catch (e: Exception) {
            runCatching { write(original) }.onFailure(e::addSuppressed)
            throw e
        }
    }

    private fun currentName(context: Context, song: Song): String? = runCatching {
        context.contentResolver.query(song.uri, arrayOf(MediaStore.Audio.Media.DISPLAY_NAME), null, null, null)?.use { if (it.moveToFirst()) it.getString(0) else null }
    }.getOrNull()

    /**
     * Schreibt Änderungen in eine Datei. [changes] enthält nur geänderte Felder; leere Werte löschen das Feld.
     * Ein geänderter Dateiname wird über den MediaStore umbenannt (die Datei bleibt im Ordner).
     * [lists] sind Felder mit mehreren Werten. Mit [check] kommen die Werte von einem anderen Gerät: Dann ist es keine Änderung dieses Geräts.
     * Braucht die Schreibfreigabe des Nutzers (siehe [MediaStore.createWriteRequest]).
     */
    suspend fun write(
        context: Context,
        song: Song,
        changes: Map<String, String>,
        cover: CoverChange = CoverChange.Keep,
        characters: TagFormat.FilenameCharacters = TagFormat.FilenameCharacters.Similar,
        lists: Map<String, List<String>> = emptyMap(),
        check: TagCheck? = null,
    ) = withContext(Dispatchers.IO) {
        val tagChanges = changes.filterKeys { it in keys }
        val newBase = changes[TagFields.FILENAME]?.let { TagFormat.sanitizeFilename(it, characters) }
        var displayName = song.displayName
        val recording = journal.takeIf { check == null }?.begin(song.id, song.toWorkInput(), changes, when (cover) {
            CoverChange.Keep -> null
            CoverChange.Remove -> "removed"
            is CoverChange.Set -> "set"
        })
        try {
            if (tagChanges.isNotEmpty() || lists.isNotEmpty() || cover != CoverChange.Keep) {
                val file = copyToCache(context, song)
                val original = File(file.path + ".orig")
                try {
                    file.copyTo(original, overwrite = true)
                    val before = recording?.let { runCatching { readValues(file) }.getOrNull() }
                    check?.before(TagSyncFields.of(readValues(file), null))
                    writeFile(file, tagChanges, cover, lists)
                    check?.after(TagSyncFields.of(readValues(file), null))
                    recording?.planTags(before, runCatching { readValues(file) }.getOrNull())
                    replaceContent(file, original) {
                        // "wt": Datei kürzen und vollständig ersetzen.
                        context.contentResolver.openOutputStream(song.uri, "wt") ?: throw TextException(R.string.file_not_writable, song.displayName)
                    }
                    recording?.tagsWritten()
                } finally {
                    file.delete()
                    original.delete()
                }
            }

            if (!newBase.isNullOrBlank() && newBase != song.fileBaseName) {
                displayName = if (song.fileExtension.isNotEmpty()) "$newBase.${song.fileExtension}" else newBase
                recording?.planName(newBase)
                val values = ContentValues().apply { put(MediaStore.Audio.Media.DISPLAY_NAME, displayName) }
                context.contentResolver.update(song.uri, values, null, null)
                // Der MediaStore kann den Namen ändern, etwa wenn es ihn schon gibt.
                val name = (currentName(context, song) ?: song.displayName).substringBeforeLast('.')
                recording?.renamed(name)
                check?.name(name)
            }
        } finally {
            recording?.finish()
        }

        // Neu einlesen lassen, damit Bibliothek und andere Apps die Tags sehen.
        val path = File(Environment.getExternalStorageDirectory(), song.relativePath + displayName).absolutePath
        MediaScannerConnection.scanFile(context, arrayOf(path), null, null)
    }
}

sealed interface CoverChange {
    data object Keep : CoverChange
    data object Remove : CoverChange
    data class Set(val data: ByteArray, val mime: String) : CoverChange
}
