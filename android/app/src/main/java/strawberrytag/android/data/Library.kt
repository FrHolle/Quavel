package strawberrytag.android.data

import android.content.ContentUris
import android.content.Context
import android.net.Uri
import android.provider.MediaStore
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import strawberrytag.android.R
import strawberrytag.android.tagging.TagReader
import java.io.File
import java.io.FileInputStream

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
    val isMp3: Boolean get() = mimeType == "audio/mpeg" || fileExtension.equals("mp3", ignoreCase = true)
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

/**
 * Die Titel eines Ordners nach Dateiname. Enthält er genau ein Album mit eindeutigen Nummern, gelten CD- und Titelnummer:
 * Bei mehreren CDs beginnen die Dateinamen oft auf jeder CD wieder bei 01, die Kapitel eines Hörbuchs kämen durcheinander.
 */
fun sortedInFolder(songs: List<Song>): List<Song> {
    val album = songs.firstOrNull()?.album.orEmpty()
    val oneAlbum = album.isNotBlank() && songs.all { it.album == album }
    val numbered = songs.all { it.track > 0 } && songs.distinctBy { it.disc to it.track }.size == songs.size
    return if (oneAlbum && numbered) songs.sortedWith(compareBy({ it.disc }, { it.track })) else songs.sortedBy { it.displayName }
}

/** Ob der Titel nur der Dateiname ist, mit oder ohne Endung; Groß- und Kleinschreibung spielt keine Rolle. */
fun titleIsFilename(title: String, displayName: String): Boolean =
    title.equals(displayName, ignoreCase = true) || title.equals(displayName.substringBeforeLast('.'), ignoreCase = true)

/** Die Felder, die [withFileTags] braucht; Songtexte und Kommentare bleiben außen vor. */
private val libraryFields = setOf("title", "artist", "album", "albumartist", "genre", "composer", "track", "disc", "year", TagReader.LENGTH)

/** Der Titel mit den Tags aus der Datei. Nur der Titelname fällt auf den MediaStore zurück, der dann den Dateinamen nennt. */
fun Song.withFileTags(tags: Map<String, String>): Song = copy(
    title = tags["title"] ?: title,
    artist = tags["artist"].orEmpty(),
    album = tags["album"].orEmpty(),
    albumArtist = tags["albumartist"].orEmpty(),
    genre = tags["genre"].orEmpty(),
    composer = tags["composer"].orEmpty(),
    track = TagReader.number(tags["track"]),
    disc = TagReader.number(tags["disc"]),
    year = TagReader.year(tags["year"]),
    durationMs = tags[TagReader.LENGTH]?.toLongOrNull() ?: durationMs,
)

/**
 * Findet die Musik über den MediaStore und liest die Tags aus den Dateien selbst, weil Android einige davon übergeht.
 * Nichts verlässt das Gerät.
 */
class MediaStoreLibrary(private val context: Context) {
    private class Row(val song: Song, val stamp: String)

    private val cache = TagCache(File(context.cacheDir, "tags.bin"))
    private var known: Map<Long, TagCache.Entry>? = null
    private val mutex = Mutex()

    /**
     * Liest die Bibliothek. Sind viele Dateien neu, etwa beim ersten Start, geht vorab ein Stand mit den Angaben
     * des MediaStore an [onPreview]. Die Titel in [changed] werden auf jeden Fall neu gelesen.
     */
    suspend fun load(changed: Set<Long> = emptySet(), onPreview: (LibrarySnapshot) -> Unit = {}): LibrarySnapshot = withContext(Dispatchers.IO) {
        mutex.withLock {
            val rows = querySongs()
            val old = known ?: cache.load()
            val current = rows.filter { it.song.id !in changed }
                .mapNotNull { row -> old[row.song.id]?.takeIf { it.stamp == row.stamp }?.let { row.song.id to it } }.toMap()
            val missing = rows.filter { it.song.id !in current }
            if (missing.size > PREVIEW_FROM) onPreview(snapshot(rows.map { row -> current[row.song.id]?.let { row.song.withFileTags(it.tags) } ?: row.song }))
            val read = missing.chunked((missing.size / READERS + 1)).map { part ->
                async { part.mapNotNull { row -> readTags(row.song)?.let { row.song.id to TagCache.Entry(row.stamp, it) } } }
            }.awaitAll().flatten()
            val entries = current + read
            if (read.isNotEmpty() || entries.size != old.size) cache.save(entries)
            known = entries
            snapshot(rows.map { row -> entries[row.song.id]?.let { row.song.withFileTags(it.tags) } ?: row.song })
        }
    }

    /** null, wenn das Format nicht unterstützt wird oder die Datei nicht lesbar ist; dann gelten die Angaben des MediaStore. */
    private fun readTags(song: Song): Map<String, String>? = runCatching {
        context.contentResolver.openFileDescriptor(song.uri, "r")?.use { fd ->
            FileInputStream(fd.fileDescriptor).use { TagReader.read(it.channel, song.isMp3) }
        }
    }.getOrNull()?.filter { (field, value) -> field in libraryFields && value.length <= MAX_VALUE }

    private fun snapshot(songs: List<Song>): LibrarySnapshot {
        val noGenre = context.getString(R.string.no_genre)
        return LibrarySnapshot(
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
                .map { (name, list) -> Group(name, sortedInFolder(list)) }
                .sortedWith(compareBy(String.CASE_INSENSITIVE_ORDER) { it.name }),
            loaded = true,
        )
    }

    private fun querySongs(): List<Row> {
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
            MediaStore.Audio.Media.SIZE,
            MediaStore.Audio.Media.DATE_MODIFIED,
            MediaStore.Audio.Media.GENERATION_MODIFIED,
        )
        val result = ArrayList<Row>()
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
                val song = Song(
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
                // Der Pfad gehört dazu, weil der MediaStore nach einem Neuaufbau IDs anders vergibt.
                val stamp = listOf(
                    str(MediaStore.Audio.Media.SIZE), str(MediaStore.Audio.Media.DATE_MODIFIED),
                    str(MediaStore.Audio.Media.GENERATION_MODIFIED), song.relativePath + song.displayName,
                ).joinToString("|")
                result += Row(song, stamp)
            }
        }
        return result
    }

    private companion object {
        const val PREVIEW_FROM = 50
        const val READERS = 6
        const val MAX_VALUE = 10_000
    }
}

fun formatDuration(ms: Long): String {
    val total = (ms / 1000).coerceAtLeast(0)
    val h = total / 3600
    val m = (total % 3600) / 60
    val s = total % 60
    return if (h > 0) "%d:%02d:%02d".format(h, m, s) else "%d:%02d".format(m, s)
}
