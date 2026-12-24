package strawberrytag.android.data

import android.content.ContentUris
import android.content.Context
import android.net.Uri
import android.provider.MediaStore
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import strawberrytag.android.R

/** Ein Titel aus dem MediaStore. Felder wie in der Tag-Tabelle des Desktop-Quavel. */
data class Song(
    val id: Long,
    val uri: Uri,
    val title: String,
    val artist: String,
    val album: String,
    val albumArtist: String,
    val albumId: Long,
    val genre: String,
    val composer: String,
    val track: Int,
    val disc: Int,
    val year: Int,
    val durationMs: Long,
    val displayName: String,
    val relativePath: String,
    val mimeType: String,
    val bitrate: Int,
    val dateAdded: Long,
    /** Laut MediaStore Podcast bzw. Hörbuch (für Hörpositionen). */
    val isPodcast: Boolean = false,
    val isAudiobook: Boolean = false,
) {
    /** Interpreten einzeln, wie bei Mehrfachwerten (`;`, `/`, ` feat. `) üblich. */
    val artists: List<String> get() = splitArtists(artist)
    val folder: String get() = relativePath.trimEnd('/')
    val fileExtension: String get() = displayName.substringAfterLast('.', "")
    val fileBaseName: String get() = displayName.substringBeforeLast('.')
}

data class Album(val id: Long, val title: String, val artist: String, val year: Int, val songs: List<Song>) {
    val coverSong: Song get() = songs.first()
}

data class Group(val name: String, val songs: List<Song>)

data class LibrarySnapshot(
    val songs: List<Song> = emptyList(),
    val albums: List<Album> = emptyList(),
    val artists: List<Group> = emptyList(),
    val genres: List<Group> = emptyList(),
    val folders: List<Group> = emptyList(),
    /** Aus, solange die Bibliothek noch nicht gelesen wurde; eine leere Bibliothek ist trotzdem geladen. */
    val loaded: Boolean = false,
)

private val artistSeparators = Regex("""\s*(;|\s/\s|\s+feat\.?\s+|\s+ft\.?\s+|\s+featuring\s+)\s*""", RegexOption.IGNORE_CASE)

fun splitArtists(value: String): List<String> =
    value.split(artistSeparators).map { it.trim() }.filter { it.isNotEmpty() }.ifEmpty { listOf(value) }

/** Ob der Titel nur der Dateiname ist, mit oder ohne Endung; Groß- und Kleinschreibung spielt keine Rolle. */
fun titleIsFilename(title: String, displayName: String): Boolean =
    title.equals(displayName, ignoreCase = true) || title.equals(displayName.substringBeforeLast('.'), ignoreCase = true)

/** Liest die Musik aus dem MediaStore. Nichts verlässt das Gerät. */
class MediaStoreLibrary(private val context: Context) {

    suspend fun load(): LibrarySnapshot = withContext(Dispatchers.IO) {
        val songs = querySongs()
        val noGenre = context.getString(R.string.no_genre)
        LibrarySnapshot(
            songs = songs.sortedWith(compareBy(String.CASE_INSENSITIVE_ORDER) { it.title }),
            albums = songs.groupBy { it.albumId }.map { (id, list) ->
                val sorted = list.sortedWith(compareBy({ it.disc }, { it.track }, { it.displayName }))
                val first = sorted.first()
                Album(id, first.album, first.albumArtist.ifBlank { first.artist }, sorted.maxOf { it.year }, sorted)
            }.sortedWith(compareBy(String.CASE_INSENSITIVE_ORDER) { it.title }),
            artists = songs.flatMap { s -> s.artists.map { it to s } }
                .groupBy({ it.first }, { it.second })
                .map { (name, list) -> Group(name, list.sortedWith(compareBy({ it.album }, { it.disc }, { it.track }))) }
                .sortedWith(compareBy(String.CASE_INSENSITIVE_ORDER) { it.name }),
            // Titel ohne Genre haben einen leeren Namen, einsortiert nach ihrer Beschriftung.
            genres = songs.groupBy { it.genre.ifBlank { "" } }
                .map { (name, list) -> Group(name, list) }
                .sortedWith(compareBy(String.CASE_INSENSITIVE_ORDER) { it.name.ifBlank { noGenre } }),
            folders = songs.groupBy { it.folder }
                .map { (name, list) -> Group(name, list.sortedBy { it.displayName }) }
                .sortedWith(compareBy(String.CASE_INSENSITIVE_ORDER) { it.name }),
            loaded = true,
        )
    }

    private fun querySongs(): List<Song> {
        val collection = MediaStore.Audio.Media.getContentUri(MediaStore.VOLUME_EXTERNAL)
        val projection = arrayOf(
            MediaStore.Audio.Media._ID,
            MediaStore.Audio.Media.TITLE,
            MediaStore.Audio.Media.ARTIST,
            MediaStore.Audio.Media.ALBUM,
            MediaStore.Audio.Media.ALBUM_ARTIST,
            MediaStore.Audio.Media.ALBUM_ID,
            MediaStore.Audio.Media.GENRE,
            MediaStore.Audio.Media.COMPOSER,
            MediaStore.Audio.Media.CD_TRACK_NUMBER,
            MediaStore.Audio.Media.DISC_NUMBER,
            MediaStore.Audio.Media.TRACK,
            MediaStore.Audio.Media.YEAR,
            MediaStore.Audio.Media.DURATION,
            MediaStore.Audio.Media.DISPLAY_NAME,
            MediaStore.Audio.Media.RELATIVE_PATH,
            MediaStore.Audio.Media.MIME_TYPE,
            MediaStore.Audio.Media.BITRATE,
            MediaStore.Audio.Media.DATE_ADDED,
            MediaStore.Audio.Media.IS_PODCAST,
            MediaStore.Audio.Media.IS_AUDIOBOOK,
        )
        val result = ArrayList<Song>()
        context.contentResolver.query(
            collection, projection,
            // Auch Podcasts und Hörbücher, die Android nicht als Musik einstuft.
            "${MediaStore.Audio.Media.IS_MUSIC} != 0 OR ${MediaStore.Audio.Media.IS_PODCAST} != 0 OR " +
                "${MediaStore.Audio.Media.IS_AUDIOBOOK} != 0",
            null, null,
        )?.use { c ->
            val idCol = c.getColumnIndexOrThrow(MediaStore.Audio.Media._ID)
            fun str(name: String) = c.getString(c.getColumnIndexOrThrow(name)).orEmpty().let { if (it == "<unknown>") "" else it }
            fun int(name: String) = c.getInt(c.getColumnIndexOrThrow(name))
            while (c.moveToNext()) {
                val id = c.getLong(idCol)
                // CD_TRACK_NUMBER ist z. B. "3/12"; TRACK kodiert Disc*1000+Track.
                val trackRaw = str(MediaStore.Audio.Media.CD_TRACK_NUMBER).substringBefore('/').toIntOrNull()
                val legacy = int(MediaStore.Audio.Media.TRACK)
                val disc = str(MediaStore.Audio.Media.DISC_NUMBER).substringBefore('/').toIntOrNull() ?: (legacy / 1000)
                result += Song(
                    id = id,
                    uri = ContentUris.withAppendedId(collection, id),
                    title = str(MediaStore.Audio.Media.TITLE).ifBlank { str(MediaStore.Audio.Media.DISPLAY_NAME) },
                    artist = str(MediaStore.Audio.Media.ARTIST),
                    album = str(MediaStore.Audio.Media.ALBUM),
                    albumArtist = str(MediaStore.Audio.Media.ALBUM_ARTIST),
                    albumId = c.getLong(c.getColumnIndexOrThrow(MediaStore.Audio.Media.ALBUM_ID)),
                    genre = str(MediaStore.Audio.Media.GENRE),
                    composer = str(MediaStore.Audio.Media.COMPOSER),
                    track = trackRaw ?: (legacy % 1000),
                    disc = disc,
                    year = int(MediaStore.Audio.Media.YEAR),
                    durationMs = c.getLong(c.getColumnIndexOrThrow(MediaStore.Audio.Media.DURATION)),
                    displayName = str(MediaStore.Audio.Media.DISPLAY_NAME),
                    relativePath = str(MediaStore.Audio.Media.RELATIVE_PATH),
                    mimeType = str(MediaStore.Audio.Media.MIME_TYPE),
                    bitrate = int(MediaStore.Audio.Media.BITRATE),
                    dateAdded = c.getLong(c.getColumnIndexOrThrow(MediaStore.Audio.Media.DATE_ADDED)),
                    isPodcast = int(MediaStore.Audio.Media.IS_PODCAST) != 0,
                    isAudiobook = int(MediaStore.Audio.Media.IS_AUDIOBOOK) != 0,
                )
            }
        }
        return result
    }
}

fun formatDuration(ms: Long): String {
    val total = (ms / 1000).coerceAtLeast(0)
    val h = total / 3600
    val m = (total % 3600) / 60
    val s = total % 60
    return if (h > 0) "%d:%02d:%02d".format(h, m, s) else "%d:%02d".format(m, s)
}
