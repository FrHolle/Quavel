package strawberrytag.android.tagging

import android.content.ContentValues
import android.content.Context
import android.media.MediaScannerConnection
import android.os.Environment
import android.provider.MediaStore
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.jaudiotagger.audio.AudioFileIO
import org.jaudiotagger.tag.FieldKey
import org.jaudiotagger.tag.Tag
import org.jaudiotagger.tag.TagOptionSingleton
import org.jaudiotagger.tag.id3.AbstractID3v2Frame
import org.jaudiotagger.tag.id3.AbstractID3v2Tag
import org.jaudiotagger.tag.id3.framebody.FrameBodySYLT
import org.jaudiotagger.tag.images.ArtworkFactory
import strawberrytag.android.data.Song
import strawberrytag.android.lyrics.Lrc
import strawberrytag.android.lyrics.SyncedFrame
import java.io.File
import java.util.logging.Level
import java.util.logging.Logger

/** Die gelesenen Tags einer Datei. */
data class FileTags(
    val values: Map<String, String>,
    val cover: ByteArray?,
    val coverMime: String?,
    /** Synchronisierter Songtext als LRC, wenn er in einem eigenen Feld steht. */
    val syncedLyrics: String = "",
)

/**
 * Lesen und Schreiben von Tags über jaudiotagger.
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

    init {
        TagOptionSingleton.getInstance().isAndroid = true
        Logger.getLogger("org.jaudiotagger").level = Level.WARNING
    }

    private fun workFile(context: Context, song: Song): File {
        val dir = File(context.cacheDir, "tagwork").apply { mkdirs() }
        // Nur Buchstaben und Ziffern: Der Name kommt aus dem MediaStore und landet in einem Pfad.
        val ext = song.fileExtension.filter { it.isLetterOrDigit() }.take(8).ifBlank { "mp3" }
        return File(dir, "${song.id}.$ext")
    }

    private fun copyToCache(context: Context, song: Song): File {
        val file = workFile(context, song)
        context.contentResolver.openInputStream(song.uri).use { input ->
            requireNotNull(input) { "Datei nicht lesbar: ${song.displayName}" }
            file.outputStream().use { input.copyTo(it) }
        }
        return file
    }

    suspend fun read(context: Context, song: Song): FileTags = withContext(Dispatchers.IO) {
        val file = copyToCache(context, song)
        try {
            val audio = AudioFileIO.read(file)
            val tag = audio.tag
            val values = LinkedHashMap<String, String>()
            for ((name, key) in keys) values[name] = tag?.let { runCatching { it.getFirst(key) }.getOrNull() }.orEmpty()
            values[TagFields.FILENAME] = song.fileBaseName
            val art = tag?.firstArtwork
            FileTags(values, art?.binaryData, art?.mimeType, tag?.let { runCatching { syncedLyrics(it) }.getOrNull() }.orEmpty())
        } finally {
            file.delete()
        }
    }

    /** Bei ID3 das Feld SYLT, nur mit Zeiten in Millisekunden. */
    private fun syncedLyrics(tag: Tag): String {
        val frames = (tag as? AbstractID3v2Tag)?.getFrame("SYLT").orEmpty()
        return frames.firstNotNullOfOrNull { field ->
            val body = (field as? AbstractID3v2Frame)?.body as? FrameBodySYLT
            body?.takeIf { it.timeStampFormat == 2 }?.let { SyncedFrame.toLrc(it.lyrics, it.textEncoding.toInt()) }?.takeIf(Lrc::isSynced)
        }.orEmpty()
    }

    /**
     * Schreibt Änderungen in eine Datei. [changes] enthält nur geänderte Felder; leere Werte löschen das Feld.
     * Ein geänderter Dateiname wird über den MediaStore umbenannt (die Datei bleibt im Ordner).
     * Braucht die Schreibfreigabe des Nutzers (siehe [MediaStore.createWriteRequest]).
     */
    suspend fun write(
        context: Context,
        song: Song,
        changes: Map<String, String>,
        cover: CoverChange = CoverChange.Keep,
        characters: TagFormat.FilenameCharacters = TagFormat.FilenameCharacters.Similar,
    ) = withContext(Dispatchers.IO) {
        val tagChanges = changes.filterKeys { it in keys }
        if (tagChanges.isNotEmpty() || cover != CoverChange.Keep) {
            val file = copyToCache(context, song)
            try {
                val audio = AudioFileIO.read(file)
                val tag = audio.tagOrCreateAndSetDefault
                for ((field, value) in tagChanges) {
                    val key = keys.getValue(field)
                    if (value.isBlank()) tag.deleteField(key) else tag.setField(key, value)
                }
                when (cover) {
                    CoverChange.Keep -> Unit
                    CoverChange.Remove -> tag.deleteArtworkField()
                    is CoverChange.Set -> {
                        tag.deleteArtworkField()
                        val art = ArtworkFactory.getNew().apply {
                            binaryData = cover.data
                            mimeType = cover.mime
                            pictureType = 3 // Vorderseite
                        }
                        tag.setField(art)
                    }
                }
                audio.commit()
                // "wt": Datei kürzen und vollständig ersetzen.
                context.contentResolver.openOutputStream(song.uri, "wt").use { out ->
                    requireNotNull(out) { "Datei nicht schreibbar: ${song.displayName}" }
                    file.inputStream().use { it.copyTo(out) }
                }
            } finally {
                file.delete()
            }
        }

        val newBase = changes[TagFields.FILENAME]?.let { TagFormat.sanitizeFilename(it, characters) }
        var displayName = song.displayName
        if (!newBase.isNullOrBlank() && newBase != song.fileBaseName) {
            displayName = if (song.fileExtension.isNotEmpty()) "$newBase.${song.fileExtension}" else newBase
            val values = ContentValues().apply { put(MediaStore.Audio.Media.DISPLAY_NAME, displayName) }
            context.contentResolver.update(song.uri, values, null, null)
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
