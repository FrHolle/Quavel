package strawberrytag.android.resume

import java.text.Normalizer
import strawberrytag.android.data.Song

/**
 * Die Angaben eines Titels, die Erkennung und Schlüssel brauchen.
 * Eigene Klasse statt [Song], damit die Logik ohne Android-Klassen testbar bleibt.
 */
data class WorkInput(
    val title: String,
    val album: String,
    val albumArtist: String,
    val artist: String,
    val genre: String,
    val track: Int,
    val disc: Int,
    val durationMs: Long,
    val fileName: String,
    val folder: String,
    val musicbrainzTrackId: String = "",
    val musicbrainzRecordingId: String = "",
    val musicbrainzAlbumId: String = "",
    /** MediaStore `IS_PODCAST` / `IS_AUDIOBOOK`. */
    val isPodcast: Boolean = false,
    val isAudiobook: Boolean = false,
) {
    val effectiveAlbumArtist: String get() = albumArtist.ifBlank { artist }
}

fun Song.toWorkInput(isPodcast: Boolean = false, isAudiobook: Boolean = false) = WorkInput(
    title = title, album = album, albumArtist = albumArtist, artist = artist, genre = genre,
    track = track, disc = disc, durationMs = durationMs, fileName = displayName, folder = folder,
    isPodcast = isPodcast, isAudiobook = isAudiobook,
)

/**
 * Erkennt Hörwerke und bildet Werk- und Titel-Schlüssel – genau wie `src/resume/workkey.cpp` am Desktop,
 * sonst passen die Lesezeichen später beim Sync nicht zusammen. Gleiche Testfälle in `ResumeLogicTest`.
 */
object WorkKey {
    val DEFAULT_GENRES = listOf(
        "hörbuch", "hoerbuch", "audiobook", "audio book", "hörspiel", "hoerspiel",
        "radio play", "radio drama", "podcast", "spoken word", "speech", "lesung",
    )

    private val whitespace = Regex("[\\p{javaWhitespace}\\p{Z}]+")

    /** Unicode NFKC, Kleinbuchstaben, Leerraum zusammengefasst, Artikel bleiben. */
    fun normalizeKeyPart(text: String): String =
        Normalizer.normalize(text, Normalizer.Form.NFKC).lowercase().replace(whitespace, " ").trim()

    fun isSingleFile(input: WorkInput) = input.fileName.endsWith(".m4b", ignoreCase = true)

    /** "audiobook", "drama", "podcast" oder "" für Musik. */
    fun detectKind(input: WorkInput, genres: List<String> = DEFAULT_GENRES): String {
        val genre = normalizeKeyPart(input.genre)
        if (input.isPodcast || genre.contains("podcast")) return ResumeRecord.KIND_PODCAST
        if (genre.contains("hörspiel") || genre.contains("hoerspiel") || genre.contains("radio play") || genre.contains("radio drama")) {
            return ResumeRecord.KIND_DRAMA
        }
        if (input.isAudiobook || isSingleFile(input)) return ResumeRecord.KIND_AUDIOBOOK
        if (genre.isNotEmpty() && genres.any { normalizeKeyPart(it).let { g -> g.isNotEmpty() && genre.contains(g) } }) {
            return ResumeRecord.KIND_AUDIOBOOK
        }
        return ""
    }

    /** Schlüssel des Albums aus den Tags, ohne Album-Tag der Ordner; für alle Titel eines Albums gleich. */
    fun albumKey(input: WorkInput): String = when {
        input.album.isNotEmpty() -> "album:${normalizeKeyPart(input.effectiveAlbumArtist)}|${normalizeKeyPart(input.album)}"
        // Lokaler Ordner, bis der Sync Bibliotheks-Wurzel + relativen Ordner einsetzt.
        input.folder.isNotEmpty() -> "dir:${input.folder}"
        else -> ""
    }

    /** Titel-Schlüssel: `mb:`, `mbr:`, sonst `meta:` (Länge auf 2 s gerundet). */
    fun songKey(input: WorkInput): String {
        if (input.musicbrainzTrackId.isNotEmpty()) return "mb:${input.musicbrainzTrackId}"
        if (input.musicbrainzRecordingId.isNotEmpty() && input.musicbrainzAlbumId.isNotEmpty()) {
            return "mbr:${input.musicbrainzRecordingId}|${input.musicbrainzAlbumId}"
        }
        return metaKey(input)
    }

    /** Titel-Schlüssel aus den Tags, den jedes Gerät bilden kann, auch ohne die MusicBrainz-IDs zu lesen. */
    fun metaKey(input: WorkInput): String {
        val lengthSec = if (input.durationMs > 0) input.durationMs / 1000 else 0
        val rounded = (lengthSec / 2.0).roundHalfAwayFromZero() * 2
        return "meta:${normalizeKeyPart(input.effectiveAlbumArtist)}|${normalizeKeyPart(input.album)}|${input.disc.coerceAtLeast(0)}|${input.track.coerceAtLeast(0)}|${normalizeKeyPart(input.title)}|$rounded"
    }

    private val chapter = Regex("""^(meta:.*?\|\d+\|[1-9]\d*)\|.*\|([1-9]\d*)$""", RegexOption.DOT_MATCHES_ALL)

    /** Ein `meta:`-Schlüssel ohne den Titelnamen: Album, CD, Nummer und Länge; null ohne Nummer oder Länge. */
    fun chapterOf(key: String): Pair<String, String>? = chapter.find(key)?.destructured?.let { (start, length) -> start to length }

    /** Werk-Schlüssel: Podcast-Folge und `.m4b` sind eigene Werke, sonst Album, ohne Album der Ordner. */
    fun forSong(input: WorkInput, kind: String): String {
        if (kind == ResumeRecord.KIND_PODCAST || isSingleFile(input)) return songKey(input)
        if (input.musicbrainzAlbumId.isNotEmpty()) return "mbalbum:${input.musicbrainzAlbumId}"
        return albumKey(input).ifEmpty { songKey(input) }
    }

    /** Wie qRound64 am Desktop: .5 rundet von null weg. */
    private fun Double.roundHalfAwayFromZero(): Long = if (this >= 0) (this + 0.5).toLong() else -((-this + 0.5).toLong())
}
