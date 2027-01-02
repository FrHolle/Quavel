package strawberrytag.android.auto

import androidx.annotation.DrawableRes
import java.text.Normalizer
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.data.Album
import strawberrytag.android.data.AlbumSort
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
    /** Titel, dessen Cover gezeigt wird. */
    val cover: Long? = null,
    /** Kennung des Senders, dessen Bild gezeigt wird. */
    val station: String? = null,
    /** Cover-ID auf dem eigenen Server. */
    val serverCover: String? = null,
    @get:DrawableRes val icon: Int? = null,
    /** Ob der Inhalt des Ordners als Kacheln mit Cover erscheint statt als Liste. */
    val grid: Boolean = false,
    /** Gehörter Anteil eines Hörwerks von 0 bis 1; null, wenn das hier nichts bedeutet. */
    val progress: Double? = null,
)

/** Was ein Eintrag abspielt. */
data class AutoStart(
    val songs: List<Song>,
    val index: Int,
    val positionMs: Long = 0,
    /** Die Stelle steht schon fest („Weiterhören“, „Von vorn“) und wird nicht durch die gemerkte ersetzt. */
    val chosen: Boolean = false,
    val shuffle: Boolean = false,
)

/** Playlist mit den Titeln, die es auf dem Gerät gibt. */
data class AutoPlaylist(val id: String, val title: UiText, val songs: List<Song>)

/**
 * Menü für Android Auto aus einem Stand der Bibliothek.
 * Media3 kürzt zu große Antworten ohne Meldung, deshalb hat keine Ebene mehr als [limit] Einträge: Lange Listen
 * werden nach Anfangsbuchstaben geteilt, was keine Reihenfolge nach Namen hat, in Teile zu [limit].
 */
class AutoTree(
    internal val library: LibrarySnapshot,
    internal val works: List<SpokenWork<Song>>,
    private val records: List<ResumeRecord>,
    private val nowMs: Long,
    private val limit: Int = LIMIT,
    /** Ohne leere. */
    internal val playlists: List<AutoPlaylist> = emptyList(),
) {
    private class Named(val name: String, val entry: AutoEntry)

    /** Inhalt eines Ordners; null, wenn es ihn nicht (mehr) gibt oder [id] kein Ordner ist. */
    fun children(id: String): List<AutoEntry>? {
        val parts = AutoId.parts(id)
        return when (parts.firstOrNull()) {
            AutoId.ROOT -> tabs
            AutoId.START -> startEntries()
            AutoId.MUSIC -> musicLists.filter { it.first != PLAYLISTS || playlists.isNotEmpty() }.map { (list, title) ->
                AutoEntry(AutoId.of(AutoId.LIST, list), UiText.Res(title), grid = list == ALBUMS && library.albums.size <= limit)
            }
            AutoId.WORKS -> split(parts, 1, workEntries(), grid = true)
            AutoId.LIST -> list(parts)
            AutoId.ALBUM, AutoId.ARTIST, AutoId.GENRE, AutoId.FOLDER, AutoId.PLAYLIST -> {
                val source = parts.take(2)
                songsOf(source)?.let { songs -> split(parts, 2, songs.map { songEntry(source, it) }) }
            }
            AutoId.WORK -> work(parts.getOrNull(1))?.let { split(parts, 2, chapters(it)) }
            else -> null
        }
    }

    /** Der Eintrag selbst, ohne Überschrift; null, wenn es ihn nicht (mehr) gibt. */
    fun entry(id: String): AutoEntry? {
        tabs.firstOrNull { it.id == id }?.let { return it }
        if (children(id) != null) return AutoEntry(id, titleOf(AutoId.parts(id)))
        if (id == AutoId.SHUFFLE) return shuffleEntry.takeIf { music.isNotEmpty() }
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
            AutoId.SHUFFLE -> if (music.isEmpty()) null else AutoStart(music, 0, shuffle = true)
            AutoId.RESTART -> work(parts.getOrNull(1))?.let { AutoStart(it.songs, 0, chosen = true) }
            else -> null
        }
    }

    private fun titleOf(parts: List<String>): UiText = when (parts[0]) {
        AutoId.ROOT -> UiText.Raw("Quavel")
        AutoId.START, AutoId.MUSIC, AutoId.WORKS -> tabs.first { it.id == parts[0] }.title
        AutoId.LIST -> UiText.Res(musicLists.first { it.first == parts[1] }.second)
        AutoId.ALBUM -> albumTitle(library.albums.first { it.id.toString() == parts[1] })
        AutoId.GENRE -> genreTitle(library.genres.byKey(parts[1])!!.name)
        AutoId.FOLDER -> named(library.folders.byKey(parts[1])!!.name.substringAfterLast('/'))
        AutoId.WORK -> UiText.Raw(work(parts[1])!!.title)
        AutoId.PLAYLIST -> playlists.first { it.id == parts[1] }.title
        else -> named(library.artists.byKey(parts[1])!!.name)
    }

    private fun songsOf(source: List<String>): List<Song>? {
        val name = source.getOrNull(1) ?: return null
        return when (source[0]) {
            AutoId.LIST -> library.songs.takeIf { name == SONGS }
            AutoId.ALBUM -> library.albums.firstOrNull { it.id.toString() == name }?.songs
            AutoId.ARTIST -> library.artists.byKey(name)?.songs
            AutoId.GENRE -> library.genres.byKey(name)?.songs
            AutoId.FOLDER -> library.folders.byKey(name)?.songs
            AutoId.WORK -> work(name)?.songs
            AutoId.PLAYLIST -> playlists.firstOrNull { it.id == name }?.songs
            else -> null
        }
    }

    private fun List<Group>.byKey(key: String) = firstOrNull { AutoId.key(it.name) == key }

    private fun work(key: String?) = works.firstOrNull { AutoId.key(it.info.work) == key }

    private fun list(parts: List<String>): List<AutoEntry>? {
        // Die Favoriten stehen vorn, eine Einteilung nach Buchstaben passt hier nicht.
        if (parts.getOrNull(1) == PLAYLISTS) return split(parts, 2, playlists.map(::playlistEntry))
        val entries = when (parts.getOrNull(1)) {
            ALBUMS -> library.albums.map { Named(it.title, albumEntry(it)) }
            ARTISTS -> library.artists.map { Named(it.name, artistEntry(it)) }
            GENRES -> library.genres.map { Named(it.name, genreEntry(it)) }
            FOLDERS -> library.folders.map {
                val name = it.name.substringAfterLast('/')
                Named(name, AutoEntry(AutoId.of(AutoId.FOLDER, AutoId.key(it.name)), named(name), UiText.Raw(it.name.substringBeforeLast('/', ""))))
            }
            SONGS -> library.songs.map { Named(it.title, songEntry(listOf(AutoId.LIST, SONGS), it)) }
            else -> return null
        }
        return byLetter(parts, entries.map { it.name to it.entry }, limit, grid = parts[1] == ALBUMS)
    }

    private fun split(parts: List<String>, depth: Int, entries: List<AutoEntry>, grid: Boolean = false) = split(parts, depth, entries, limit, grid)

    internal fun artistEntry(artist: Group) = AutoEntry(AutoId.of(AutoId.ARTIST, AutoId.key(artist.name)), named(artist.name), count(artist.songs))

    internal fun genreEntry(genre: Group) = AutoEntry(AutoId.of(AutoId.GENRE, AutoId.key(genre.name)), genreTitle(genre.name), count(genre.songs))

    internal fun playlistEntry(list: AutoPlaylist) = AutoEntry(AutoId.of(AutoId.PLAYLIST, list.id), list.title, count(list.songs))

    internal fun workId(work: SpokenWork<Song>) = AutoId.key(work.info.work)

    internal fun songEntry(source: List<String>, song: Song) = AutoEntry(
        AutoId.of(listOf(AutoId.PLAY) + source + song.id.toString()),
        if (song.title.isBlank()) UiText.Res(R.string.unknown_song) else UiText.Raw(song.title),
        UiText.Raw(song.artist), playable = true, cover = song.id,
    )

    internal fun albumEntry(album: Album) = AutoEntry(AutoId.of(AutoId.ALBUM, album.id.toString()), albumTitle(album), UiText.Raw(album.artist), cover = album.coverSong.id)

    private fun albumTitle(album: Album) = if (album.title.isBlank()) UiText.Res(R.string.unknown_album) else UiText.Raw(album.title)

    private fun genreTitle(name: String) = if (name.isBlank()) UiText.Res(R.string.no_genre) else UiText.Raw(name)

    private fun named(name: String) = if (name.isBlank()) UiText.Res(R.string.unknown) else UiText.Raw(name)

    private fun count(songs: List<Song>) = UiText.Count(R.plurals.songs_count, songs.size)

    /** Titel, die zu keinem Hörwerk gehören. */
    private val music: List<Song> by lazy {
        val spoken = works.flatMapTo(HashSet()) { work -> work.songs.map { it.id } }
        library.songs.filter { it.id !in spoken }
    }

    /** Ziele für unterwegs: weiterhören, alles zufällig, neue Alben. */
    private fun startEntries(): List<AutoEntry> {
        if (music.isEmpty()) return openEntries().take(START_WORKS)
        val ids = music.mapTo(HashSet()) { it.id }
        val albums = AlbumSort.Added.sort(library.albums.filter { it.coverSong.id in ids }).take(START_ALBUMS)
        return openEntries().take(START_WORKS) + shuffleEntry + albums.map { albumEntry(it).copy(group = UiText.Res(R.string.auto_recently_added)) }
    }

    private val shuffleEntry =
        AutoEntry(AutoId.SHUFFLE, UiText.Res(R.string.auto_shuffle_all), playable = true, group = UiText.Res(R.string.kind_music), icon = R.drawable.auto_shuffle)

    /** Angefangene Werke, zuletzt gehörte zuerst; sie laufen beim Antippen weiter. */
    private fun openEntries(): List<AutoEntry> =
        works.map { it to it.status(records, nowMs) }.filter { it.second.current >= 0 }
            .sortedWith { a, b -> ResumeRecord.compareClock(b.second.record!!.t, a.second.record!!.t) }
            .map { (work, status) ->
                AutoEntry(
                    AutoId.of(AutoId.RESUME, AutoId.key(work.info.work)), UiText.Raw(work.title), left(work, status),
                    playable = true, group = UiText.Res(R.string.continue_listening), cover = work.songs.first().id, progress = progress(work, status),
                )
            }

    /** Oben die angefangenen Werke, darunter alle nach Art. */
    private fun workEntries(): List<AutoEntry> {
        val all = works.map { it to it.status(records, nowMs) }
        return openEntries() + workKinds.flatMap { (kind, title) ->
            all.filter { it.first.info.kind == kind }.map { (work, status) -> workEntry(work, status).copy(group = UiText.Res(title)) }
        }
    }

    internal fun workEntry(work: SpokenWork<Song>, status: WorkStatus = work.status(records, nowMs)): AutoEntry {
        // Eine einzelne Datei ohne gemerkte Stelle hat nichts auszuwählen.
        val direct = work.songs.size == 1 && status.current < 0
        return AutoEntry(
            AutoId.of(if (direct) AutoId.RESTART else AutoId.WORK, workId(work)), UiText.Raw(work.title), UiText.Raw(work.artist),
            playable = direct, cover = work.songs.first().id, progress = progress(work, status),
        )
    }

    private fun progress(work: SpokenWork<Song>, status: WorkStatus): Double = when {
        status.finished -> 1.0
        status.current < 0 || work.lengthMs <= 0 -> 0.0
        else -> (status.positionMs.toDouble() / work.lengthMs).coerceIn(0.0, 1.0)
    }

    private fun left(work: SpokenWork<Song>, status: WorkStatus) = UiText.Res(R.string.time_left, formatDuration(work.lengthMs - status.positionMs))

    private fun chapters(work: SpokenWork<Song>): List<AutoEntry> = buildList {
        val status = work.status(records, nowMs)
        val key = AutoId.key(work.info.work)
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
        private const val START_WORKS = 10
        private const val START_ALBUMS = 20

        private const val PLAYLISTS = "playlists"
        private const val ALBUMS = "albums"
        private const val ARTISTS = "artists"
        private const val GENRES = "genres"
        private const val FOLDERS = "folders"
        private const val SONGS = "songs"
        private const val OTHER = "#"

        val tabs = listOf(
            AutoEntry(AutoId.START, UiText.Res(R.string.auto_tab_start), icon = R.drawable.auto_start, grid = true),
            AutoEntry(AutoId.MUSIC, UiText.Res(R.string.kind_music), icon = R.drawable.auto_music),
            AutoEntry(AutoId.WORKS, UiText.Res(R.string.spoken_word), icon = R.drawable.auto_works, grid = true),
        )

        private val musicLists = listOf(
            PLAYLISTS to R.string.tab_playlists, ALBUMS to R.string.tab_albums, ARTISTS to R.string.tab_artists, GENRES to R.string.tab_genres,
            FOLDERS to R.string.tab_folders, SONGS to R.string.tab_songs,
        )

        private val workKinds = listOf(
            ResumeRecord.KIND_AUDIOBOOK to R.string.audiobooks, ResumeRecord.KIND_DRAMA to R.string.dramas, ResumeRecord.KIND_PODCAST to R.string.podcasts,
        )

        /** Teilt eine lange Liste nach den Anfangsbuchstaben der Namen; die Kennung der ganzen Liste hat zwei Teile. */
        internal fun byLetter(parts: List<String>, entries: List<Pair<String, AutoEntry>>, limit: Int, grid: Boolean): List<AutoEntry>? {
            if (entries.size <= limit) return entries.map { it.second }
            val letters = entries.groupBy { letterOf(it.first) }.toSortedMap(compareBy({ it != OTHER }, { it }))
            val letter = parts.getOrNull(2)
                ?: return letters.map { (letter, list) -> AutoEntry(AutoId.of(parts[0], parts[1], letter), UiText.Raw(letter), UiText.Raw(list.size.toString()), grid = grid && list.size <= limit) }
            return letters[letter]?.let { list -> split(parts, 3, list.map { it.second }, limit, grid) }
        }

        /** Teilt eine lange Liste in Ordner „1–200“, „201–400“ …; [depth] ist die Zahl der Teile in der Kennung der ganzen Liste. */
        internal fun split(parts: List<String>, depth: Int, entries: List<AutoEntry>, limit: Int, grid: Boolean = false): List<AutoEntry>? {
            if (parts.getOrNull(depth) == AutoId.PART) {
                return parts.getOrNull(depth + 1)?.toIntOrNull()?.let { entries.chunked(limit).getOrNull(it) }
            }
            if (entries.size <= limit) return entries
            return entries.chunked(limit).mapIndexed { i, chunk ->
                AutoEntry(AutoId.of(parts.take(depth) + listOf(AutoId.PART, i.toString())), UiText.Raw("${i * limit + 1}–${i * limit + chunk.size}"), grid = grid)
            }
        }

        /** Anfangsbuchstabe ohne Akzent, „Ä“ zählt zu „A“; `#` für alles, was nicht mit einem Buchstaben beginnt. */
        internal fun letterOf(name: String): String {
            val first = Normalizer.normalize(name.trimStart().take(2), Normalizer.Form.NFD).firstOrNull() ?: return OTHER
            return if (first.isLetter()) first.uppercase().take(1) else OTHER
        }
    }
}
