package strawberrytag.android.auto

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.data.Album
import strawberrytag.android.data.Group
import strawberrytag.android.data.LibrarySnapshot
import strawberrytag.android.data.Song
import strawberrytag.android.resume.ResumeRecord
import strawberrytag.android.resume.SpokenWork
import strawberrytag.android.resume.WorkKey
import strawberrytag.android.resume.WorkResolver
import strawberrytag.android.resume.toWorkInput

class AutoTreeTest {
    private val now = 1_800_000_000_000L

    /** Ohne Konstruktor angelegt: `Uri` gibt es in Unit-Tests nur als Attrappe, eine Adresse lässt sich hier nicht bilden. */
    private fun song(id: Long, title: String, album: String = "Album", genre: String = "Rock"): Song {
        val unsafe = Class.forName("sun.misc.Unsafe").getDeclaredField("theUnsafe").apply { isAccessible = true }.get(null)
        val song = unsafe.javaClass.getMethod("allocateInstance", Class::class.java).invoke(unsafe, Song::class.java) as Song
        mapOf(
            "id" to id, "title" to title, "artist" to "AC/DC", "album" to album, "albumArtist" to "", "albumId" to album.hashCode().toLong(),
            "genre" to genre, "composer" to "", "track" to id.toInt(), "durationMs" to 600_000L, "displayName" to "$title.mp3",
            "relativePath" to "Music/$album/", "mimeType" to "audio/mpeg",
        ).forEach { (name, value) -> Song::class.java.getDeclaredField(name).apply { isAccessible = true }.set(song, value) }
        return song
    }

    private fun library(songs: List<Song>) = LibrarySnapshot(
        songs = songs.sortedBy { it.title },
        albums = songs.groupBy { it.albumId }.map { (id, list) -> Album(id, list[0].album, list[0].artist, 0, list) },
        artists = songs.groupBy { it.artist }.map { Group(it.key, it.value) },
        genres = songs.groupBy { it.genre }.map { Group(it.key, it.value) },
        folders = songs.groupBy { it.folder }.map { Group(it.key, it.value) },
        loaded = true,
    )

    private fun tree(songs: List<Song>, records: List<ResumeRecord> = emptyList(), limit: Int = AutoTree.LIMIT): AutoTree {
        val resolver = WorkResolver(library = songs.map { it.toWorkInput() })
        return AutoTree(library(songs), SpokenWork.fromSongs(songs, resolver) { it.toWorkInput() }, records, now, limit)
    }

    private val book = (1L..3L).map { song(it, "Kapitel $it", "Buch", "Hörbuch") }
    private val music = (11L..13L).map { song(it, "Lied $it") }

    private fun record(song: Song, posMs: Long): ResumeRecord {
        val input = song.toWorkInput()
        return ResumeRecord(WorkKey.albumKey(input), ResumeRecord.KIND_AUDIOBOOK, WorkKey.songKey(input), posMs = posMs, t = "%015d-0000-%032x".format(now, 1))
    }

    /** Alle Titel unterhalb eines Ordners. */
    private fun AutoTree.songsBelow(id: String): List<Long> = children(id)!!.flatMap { entry ->
        if (entry.playable) start(entry.id)!!.let { listOf(it.songs[it.index].id) } else songsBelow(entry.id)
    }

    @Test fun idsKeepNamesWithSlashes() {
        assertEquals(16, AutoId.key("AC/DC".repeat(100)).length)
        val id = AutoId.of(AutoId.ARTIST, "AC/DC & Söhne 100%")
        assertEquals(listOf(AutoId.ARTIST, "AC/DC & Söhne 100%"), AutoId.parts(id))
        assertEquals(2, id.split('/').size)
        assertEquals(emptyList<String>(), AutoId.parts("%zz"))
    }

    @Test fun playlistsAppearOnlyWhenThereAreAny() {
        assertTrue(tree(music).children(AutoId.MUSIC)!!.none { it.id == AutoId.of(AutoId.LIST, "playlists") })
        val lists = listOf(AutoPlaylist("favorites", UiText.Res(R.string.server_favorites), listOf(music[2], music[0])), AutoPlaylist("a", UiText.Raw("Zug"), listOf(music[1])))
        val tree = AutoTree(library(music), emptyList(), emptyList(), now, playlists = lists)
        val folder = tree.children(AutoId.MUSIC)!!.first()
        assertEquals(listOf("favorites", "a"), tree.children(folder.id)!!.map { AutoId.parts(it.id)[1] })
        val songs = tree.children(AutoId.of(AutoId.PLAYLIST, "favorites"))!!
        assertEquals(listOf("Lied 13", "Lied 11"), songs.map { (it.title as UiText.Raw).value })
        val start = tree.start(songs[1].id)!!
        assertEquals(listOf(13L, 11L), start.songs.map { it.id })
        assertEquals(1, start.index)
        assertNull(tree.children(AutoId.of(AutoId.PLAYLIST, "weg")))
    }

    private fun search(songs: List<Song> = book + music, records: List<ResumeRecord> = emptyList()): AutoSearch {
        val resolver = WorkResolver(library = songs.map { it.toWorkInput() })
        val lists = listOf(AutoPlaylist("a", UiText.Raw("Reise"), listOf(music[1])), AutoPlaylist("favorites", UiText.Res(R.string.server_favorites), music))
        return AutoSearch(AutoTree(library(songs), SpokenWork.fromSongs(songs, resolver) { it.toWorkInput() }, records, now, playlists = lists))
    }

    @Test fun searchRanksExactNamesFirst() {
        assertEquals(listOf("beyonce", "live"), AutoSearch.words("Beyoncé – Live!"))
        fun rank(query: String, name: String, more: String = "") = AutoSearch.rank(AutoSearch.words(query), name, more)
        assertEquals(listOf(5, 4, 3, 2, 1, 0, 0), listOf(
            rank("ac dc", "AC/DC"), rank("lied", "Lied 11"), rank("lied neu", "Das neue Lied"), rank("lied band", "Lied", "Band"),
            rank("lied von band", "Lied", "Band"), rank("lied von anderen", "Lied", "Band"), rank("band", "Lied", "Band"),
        ))
        assertEquals(0, rank("x", "", ""))
    }

    @Test fun voiceCommandsFindSongsAlbumsAndArtists() {
        val song = search().start("Lied 12 von AC/DC")!!
        assertEquals("Lied 12", song.songs[song.index].title)
        assertEquals(3, song.songs.size)
        assertEquals(listOf(11L, 12L, 13L), search().start("album")!!.songs.map { it.id })
        assertTrue(search().start("ac dc")!!.shuffle)
        assertEquals(listOf(12L), search().start("Reise")!!.songs.map { it.id })
        assertNull(search().start("gibt es nicht"))
        assertNull(search().start("!?"))
        // Genannte Art geht vor.
        val same = listOf(song(21, "Rot", "Rot", "Pop"), song(22, "Blau", "Rot", "Rot"))
        assertEquals(1, search(same).start("rot", AutoSearch.Kind.Genre)!!.songs.size)
        assertEquals(2, search(same).start("rot")!!.songs.size)
    }

    @Test fun voiceCommandContinuesTheBook() {
        assertEquals(0, search().start("Buch")!!.index)
        val start = search(records = listOf(record(book[1], 120_000))).start("buch")!!
        assertEquals(1, start.index)
        assertTrue(start.chosen)
        assertTrue(start.positionMs in 60_000..120_000)
    }

    @Test fun searchResultsAreGroupedAndUsable() {
        val search = search()
        val entries = search.entries("lied")
        assertEquals(listOf(UiText.Res(R.string.tab_songs)), entries.map { it.group }.distinct())
        assertEquals(3, entries.size)
        val tree = tree(book + music)
        val mixed = search.entries("al")
        assertEquals(mixed.map { it.group }, mixed.groupBy { it.group }.values.flatten().map { it.group })
        (entries + mixed).forEach { assertTrue(it.id, if (it.playable) tree.start(it.id) != null else tree.children(it.id) != null) }
        assertEquals(emptyList<AutoEntry>(), search.entries(""))
    }

    @Test fun speedGoesUpInSteps() {
        assertEquals(listOf(1.2f, 1.5f, 1.8f, 2f, 1f), listOf(1f, 1.2f, 1.5f, 1.8f, 2f).map(AutoButtons::nextSpeed))
        assertEquals(1.5f, AutoButtons.nextSpeed(1.3f))
        assertEquals(1f, AutoButtons.nextSpeed(3f))
    }

    @Test fun rootHasAtMostFourFolders() {
        val tabs = tree(music).children(AutoId.ROOT)!!
        assertEquals(listOf(AutoId.START, AutoId.MUSIC, AutoId.WORKS), tabs.map { it.id })
        assertTrue(tabs.none { it.playable })
    }

    @Test fun songPlaysTheListItComesFrom() {
        val tree = tree(book + music)
        val album = tree.children(AutoId.of(AutoId.LIST, "albums"))!!.single { it.title == UiText.Raw("Album") }
        val start = tree.start(tree.children(album.id)!![1].id)!!
        assertEquals(music, start.songs)
        assertEquals(1, start.index)
        assertEquals(false, start.chosen)

        val artist = tree.children(AutoId.of(AutoId.LIST, "artists"))!!.single()
        assertEquals(6, tree.children(artist.id)!!.size)
    }

    @Test fun longListsAreSplitButComplete() {
        val songs = (1L..25L).map { song(it, "Song %02d".format(it)) } + song(30, "Ähre") + song(31, "Zebra") + song(32, "99")
        val tree = tree(songs, limit = 10)
        val list = AutoId.of(AutoId.LIST, "songs")
        val letters = tree.children(list)!!
        assertEquals(listOf("#", "A", "S", "Z").map { UiText.Raw(it) }, letters.map { it.title })
        assertEquals(listOf("1–10", "11–20", "21–25").map { UiText.Raw(it) }, tree.children(letters[2].id)!!.map { it.title })
        assertEquals(songs.map { it.id }.toSet(), tree.songsBelow(list).toSet())
        // Aus einem Teil heraus läuft trotzdem die ganze Liste.
        val part = tree.children(tree.children(letters[2].id)!![1].id)!!
        assertEquals(songs.size, tree.start(part[0].id)!!.songs.size)
        // Auch ein langes Album wird geteilt.
        val album = tree.children(AutoId.of(AutoId.LIST, "albums"))!!.single()
        assertEquals(songs.size, tree.songsBelow(album.id).size)
    }

    @Test fun everyFolderCanBeLookedUp() {
        val tree = tree(book + music, listOf(record(book[1], 300_000)), limit = 2)
        fun check(id: String) {
            tree.children(id)!!.forEach { entry ->
                val found = tree.entry(entry.id)
                assertNotNull(entry.id, found)
                assertEquals(entry.playable, found!!.playable)
                if (!entry.playable) check(entry.id)
            }
        }
        check(AutoId.ROOT)
    }

    @Test fun startedBookComesFirstAndContinues() {
        val tree = tree(book + music, listOf(record(book[1], 300_000)))
        val works = tree.children(AutoId.WORKS)!!
        assertEquals(listOf(UiText.Res(R.string.continue_listening), UiText.Res(R.string.audiobooks)), works.map { it.group })
        assertEquals(listOf(true, false), works.map { it.playable })

        val start = tree.start(works[0].id)!!
        assertEquals(book, start.songs)
        assertEquals(1, start.index)
        assertTrue(start.positionMs in 1..300_000)
        assertTrue(start.chosen)

        val inside = tree.children(works[1].id)!!
        assertEquals(listOf(UiText.Res(R.string.continue_listening), UiText.Res(R.string.from_start)), inside.take(2).map { it.title })
        assertEquals(5, inside.size)
        assertEquals(AutoStart(book, 0, 0, chosen = true), tree.start(inside[1].id))
        assertEquals(AutoStart(book, 2), tree.start(inside[4].id))
    }

    @Test fun singleFileStartsDirectly() {
        val tree = tree(listOf(book[0]))
        val work = tree.children(AutoId.WORKS)!!.single()
        assertTrue(work.playable)
        assertEquals(AutoStart(listOf(book[0]), 0, 0, chosen = true), tree.start(work.id))
    }

    @Test fun startOffersBooksShuffleAndNewAlbums() {
        val tree = tree(book + music, listOf(record(book[1], 300_000)))
        val start = tree.children(AutoId.START)!!
        assertEquals(listOf(R.string.continue_listening, R.string.kind_music, R.string.auto_recently_added).map { UiText.Res(it) }, start.map { it.group })
        // Gemischt wird nur Musik, und neue Alben sind keine Hörwerke.
        val shuffle = tree.start(start[1].id)!!
        assertTrue(shuffle.shuffle)
        assertEquals(music.map { it.id }.toSet(), shuffle.songs.map { it.id }.toSet())
        assertEquals(UiText.Raw("Album"), start[2].title)
        assertEquals(emptyList<AutoEntry>(), tree(emptyList()).children(AutoId.START))
        assertNull(tree(emptyList()).start(AutoId.SHUFFLE))
    }

    @Test fun worksShowCoverAndProgress() {
        val works = tree(book + music, listOf(record(book[1], 300_000))).children(AutoId.WORKS)!!
        assertTrue(works.all { it.cover == book[0].id })
        // Ein ganzes Kapitel und die Hälfte des zweiten von dreien.
        assertTrue(works.all { it.progress == 0.5 })
        assertEquals(0.0, tree(book).children(AutoId.WORKS)!!.single().progress!!, 0.0)
    }

    @Test fun coverAddressesAreChecked() {
        assertEquals(42L, CoverProvider.songId(listOf("song", "42")))
        listOf(listOf("song"), listOf("song", "-1"), listOf("song", ".."), listOf("song", "1", "2"), listOf("x", "1"), listOf("song", ""), listOf("song", "99999999999999999999"))
            .forEach { assertNull(it.toString(), CoverProvider.songId(it)) }
    }

    @Test fun unknownIdsAreRejected() {
        val tree = tree(music)
        listOf("", "play", "play/album/1", "play/album/1/2", "album/1", "list", "list/x", "work/x", "resume", "music/x/y/z", "%zz").forEach {
            if (it != "music/x/y/z") assertNull(it, tree.children(it))
            assertNull(it, tree.start(it))
        }
    }

    @Test fun letters() {
        assertEquals(listOf("A", "A", "#", "#", "К"), listOf("abba", "Ärzte", "2 Songs", "", "Кино").map(AutoTree::letterOf))
    }
}
