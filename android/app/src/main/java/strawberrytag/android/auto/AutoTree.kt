package strawberrytag.android.auto

import java.text.Normalizer
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.data.Album
import strawberrytag.android.data.Group
import strawberrytag.android.data.LibrarySnapshot
import strawberrytag.android.data.Song
import strawberrytag.android.data.formatDuration
import strawberrytag.android.resume.ResumeRecord
import strawberrytag.android.resume.SpokenWork
import strawberrytag.android.resume.WorkStatus

/** Ein Eintrag im Auto-Menü: ein Ordner oder etwas zum Abspielen. */
data class AutoEntry(
    val id: String,
    val title: UiText,
    val subtitle: UiText? = null,
    val playable: Boolean = false,
    /** Überschrift; Einträge mit derselben müssen hintereinander stehen. */
    val group: UiText? = null,
)

/** Was ein Eintrag abspielt. */
data class AutoStart(
    val songs: List<Song>,
    val index: Int,
    val positionMs: Long = 0,
    /** Die Stelle steht schon fest („Weiterhören“, „Von vorn“) und wird nicht durch die gemerkte ersetzt. */
    val chosen: Boolean = false,
)

/**
 * Menü für Android Auto aus einem Stand der Bibliothek.
 * Media3 kürzt zu große Antworten ohne Meldung, deshalb hat keine Ebene mehr als [limit] Einträge: Lange Listen
 * werden nach Anfangsbuchstaben geteilt, was keine Reihenfolge nach Namen hat, in Teile zu [limit].
 */
class AutoTree(
    private val library: LibrarySnapshot,
    private val works: List<SpokenWork<Song>>,
    private val records: List<ResumeRecord>,
    private val nowMs: Long,
    private val limit: Int = LIMIT,
) {
    private class Named(val name: String, val entry: AutoEntry)

    /** Inhalt eines Ordners; null, wenn es ihn nicht (mehr) gibt oder [id] kein Ordner ist. */
    fun children(id: String): List<AutoEntry>? {
        val parts = AutoId.parts(id)
        return when (parts.firstOrNull()) {
            AutoId.ROOT -> tabs
            AutoId.MUSIC -> musicLists.map { (list, title) -> AutoEntry(AutoId.of(AutoId.LIST, list), UiText.Res(title)) }
            AutoId.WORKS -> split(parts, 1, workEntries())
            AutoId.LIST -> list(parts)
            AutoId.ALBUM, AutoId.ARTIST, AutoId.GENRE, AutoId.FOLDER -> {
                val source = parts.take(2)
                songsOf(source)?.let { songs -> split(parts, 2, songs.map { songEntry(source, it) }) }
            }
            AutoId.WORK -> work(parts.getOrNull(1))?.let { split(parts, 2, chapters(it)) }
            else -> null
        }
    }

    /** Der Eintrag selbst, ohne Überschrift; null, wenn es ihn nicht (mehr) gibt. */
    fun entry(id: String): AutoEntry? {
        if (children(id) != null) return AutoEntry(id, titleOf(AutoId.parts(id)))
        return start(id)?.let { songEntry(emptyList(), it.songs[it.index]).copy(id = id) }
    }

    /** Titel und Startstelle zu einem Eintrag zum Abspielen; null, wenn es ihn nicht (mehr) gibt. */
    fun start(id: String): AutoStart? {
        val parts = AutoId.parts(id)
        return when (parts.firstOrNull()) {
            AutoId.PLAY -> {
                val songs = songsOf(parts.subList(1, parts.size).dropLast(1)) ?: return null
                val index = songs.indexOfFirst { it.id.toString() == parts.last() }
                if (index < 0) null else AutoStart(songs, index)
            }
            AutoId.RESUME -> {
                val work = work(parts.getOrNull(1)) ?: return null
                val status = work.status(records, nowMs)
                AutoStart(work.songs, status.current.coerceAtLeast(0), if (status.current < 0) 0 else status.resumeMs(nowMs), chosen = true)
            }
            AutoId.RESTART -> work(parts.getOrNull(1))?.let { AutoStart(it.songs, 0, chosen = true) }
            else -> null
        }
    }

    private fun titleOf(parts: List<String>): UiText = when (parts[0]) {
        AutoId.ROOT -> UiText.Raw("Quavel")
        AutoId.MUSIC, AutoId.WORKS -> tabs.first { it.id == parts[0] }.title
        AutoId.LIST -> UiText.Res(musicLists.first { it.first == parts[1] }.second)
        AutoId.ALBUM -> albumTitle(library.albums.first { it.id.toString() == parts[1] })
        AutoId.GENRE -> genreTitle(parts[1])
        AutoId.FOLDER -> UiText.Raw(parts[1].substringAfterLast('/'))
        AutoId.WORK -> UiText.Raw(work(parts[1])!!.title)
        else -> named(parts[1])
    }

    private fun songsOf(source: List<String>): List<Song>? {
        val name = source.getOrNull(1) ?: return null
        fun List<Group>.named() = firstOrNull { it.name == name }?.songs
        return when (source[0]) {
            AutoId.LIST -> library.songs.takeIf { name == SONGS }
            AutoId.ALBUM -> library.albums.firstOrNull { it.id.toString() == name }?.songs
            AutoId.ARTIST -> library.artists.named()
            AutoId.GENRE -> library.genres.named()
            AutoId.FOLDER -> library.folders.named()
            AutoId.WORK -> work(name)?.songs
            else -> null
        }
    }

    private fun work(key: String?) = works.firstOrNull { it.info.work == key }

    private fun list(parts: List<String>): List<AutoEntry>? {
        val entries = when (parts.getOrNull(1)) {
            ALBUMS -> library.albums.map { Named(it.title, albumEntry(it)) }
            ARTISTS -> library.artists.map { Named(it.name, AutoEntry(AutoId.of(AutoId.ARTIST, it.name), named(it.name), count(it.songs))) }
            GENRES -> library.genres.map { Named(it.name, AutoEntry(AutoId.of(AutoId.GENRE, it.name), genreTitle(it.name), count(it.songs))) }
            FOLDERS -> library.folders.map {
                val name = it.name.substringAfterLast('/')
                Named(name, AutoEntry(AutoId.of(AutoId.FOLDER, it.name), named(name), UiText.Raw(it.name.substringBeforeLast('/', ""))))
            }
            SONGS -> library.songs.map { Named(it.title, songEntry(listOf(AutoId.LIST, SONGS), it)) }
            else -> return null
        }
        if (entries.size <= limit) return entries.map { it.entry }
        val letters = entries.groupBy { letterOf(it.name) }.toSortedMap(compareBy({ it != OTHER }, { it }))
        val letter = parts.getOrNull(2)
            ?: return letters.map { (letter, list) -> AutoEntry(AutoId.of(AutoId.LIST, parts[1], letter), UiText.Raw(letter), UiText.Raw(list.size.toString())) }
        return letters[letter]?.let { list -> split(parts, 3, list.map { it.entry }) }
    }

    /** Teilt eine lange Liste in Ordner „1–200“, „201–400“ …; [depth] ist die Zahl der Teile in der Kennung der ganzen Liste. */
    private fun split(parts: List<String>, depth: Int, entries: List<AutoEntry>): List<AutoEntry>? {
        if (parts.getOrNull(depth) == AutoId.PART) {
            return parts.getOrNull(depth + 1)?.toIntOrNull()?.let { entries.chunked(limit).getOrNull(it) }
        }
        if (entries.size <= limit) return entries
        return entries.chunked(limit).mapIndexed { i, chunk ->
            AutoEntry(AutoId.of(parts.take(depth) + listOf(AutoId.PART, i.toString())), UiText.Raw("${i * limit + 1}–${i * limit + chunk.size}"))
        }
    }

    private fun songEntry(source: List<String>, song: Song) = AutoEntry(
        AutoId.of(listOf(AutoId.PLAY) + source + song.id.toString()),
        if (song.title.isBlank()) UiText.Res(R.string.unknown_song) else UiText.Raw(song.title),
        UiText.Raw(song.artist), playable = true,
    )

    private fun albumEntry(album: Album) = AutoEntry(AutoId.of(AutoId.ALBUM, album.id.toString()), albumTitle(album), UiText.Raw(album.artist))

    private fun albumTitle(album: Album) = if (album.title.isBlank()) UiText.Res(R.string.unknown_album) else UiText.Raw(album.title)

    private fun genreTitle(name: String) = if (name.isBlank()) UiText.Res(R.string.no_genre) else UiText.Raw(name)

    private fun named(name: String) = if (name.isBlank()) UiText.Res(R.string.unknown) else UiText.Raw(name)

    private fun count(songs: List<Song>) = UiText.Count(R.plurals.songs_count, songs.size)

    /** Oben angefangene Werke, zuletzt gehörte zuerst, sie laufen beim Antippen weiter; darunter alle nach Art. */
    private fun workEntries(): List<AutoEntry> {
        val all = works.map { it to it.status(records, nowMs) }
        val open = all.filter { it.second.current >= 0 }
            .sortedWith { a, b -> ResumeRecord.compareClock(b.second.record!!.t, a.second.record!!.t) }
            .map { (work, status) ->
                AutoEntry(
                    AutoId.of(AutoId.RESUME, work.info.work), UiText.Raw(work.title), left(work, status),
                    playable = true, group = UiText.Res(R.string.continue_listening),
                )
            }
        return open + workKinds.flatMap { (kind, title) ->
            all.filter { it.first.info.kind == kind }.map { (work, status) ->
                // Eine einzelne Datei ohne gemerkte Stelle hat nichts auszuwählen.
                val direct = work.songs.size == 1 && status.current < 0
                AutoEntry(
                    AutoId.of(if (direct) AutoId.RESTART else AutoId.WORK, work.info.work), UiText.Raw(work.title), UiText.Raw(work.artist),
                    playable = direct, group = UiText.Res(title),
                )
            }
        }
    }

    private fun left(work: SpokenWork<Song>, status: WorkStatus) = UiText.Res(R.string.time_left, formatDuration(work.lengthMs - status.positionMs))

    private fun chapters(work: SpokenWork<Song>): List<AutoEntry> = buildList {
        val status = work.status(records, nowMs)
        val key = work.info.work
        if (status.current >= 0) {
            add(AutoEntry(AutoId.of(AutoId.RESUME, key), UiText.Res(R.string.continue_listening), left(work, status), playable = true))
        }
        add(AutoEntry(AutoId.of(AutoId.RESTART, key), UiText.Res(R.string.from_start), playable = true))
        if (work.songs.size > 1) work.songs.forEach { song ->
            add(songEntry(listOf(AutoId.WORK, key), song).copy(subtitle = UiText.Raw(formatDuration(song.durationMs))))
        }
    }

    companion object {
        /** Reicht mit üblichen Tags weit unter die 256 KB, die Media3 an Android Auto weitergibt. */
        const val LIMIT = 200

        private const val ALBUMS = "albums"
        private const val ARTISTS = "artists"
        private const val GENRES = "genres"
        private const val FOLDERS = "folders"
        private const val SONGS = "songs"
        private const val OTHER = "#"

        val tabs = listOf(
            AutoEntry(AutoId.MUSIC, UiText.Res(R.string.kind_music)),
            AutoEntry(AutoId.WORKS, UiText.Res(R.string.spoken_word)),
        )

        private val musicLists = listOf(
            ALBUMS to R.string.tab_albums, ARTISTS to R.string.tab_artists, GENRES to R.string.tab_genres,
            FOLDERS to R.string.tab_folders, SONGS to R.string.tab_songs,
        )

        private val workKinds = listOf(
            ResumeRecord.KIND_AUDIOBOOK to R.string.audiobooks, ResumeRecord.KIND_DRAMA to R.string.dramas, ResumeRecord.KIND_PODCAST to R.string.podcasts,
        )

        /** Anfangsbuchstabe ohne Akzent, „Ä“ zählt zu „A“; `#` für alles, was nicht mit einem Buchstaben beginnt. */
        internal fun letterOf(name: String): String {
            val first = Normalizer.normalize(name.trimStart().take(2), Normalizer.Form.NFD).firstOrNull() ?: return OTHER
            return if (first.isLetter()) first.uppercase().take(1) else OTHER
        }
    }
}
