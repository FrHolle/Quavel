package strawberrytag.android.data

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.data.PlaylistEdits.edit
import strawberrytag.android.data.PlaylistEdits.refreshed
import strawberrytag.android.data.PlaylistEdits.withFavorites

class PlaylistsTest {
    /** Ohne Konstruktor angelegt: `Uri` gibt es in Unit-Tests nur als Attrappe. */
    private fun song(id: Long, path: String, title: String = "Lied $id", artist: String = "Band", ms: Long = 180_000 + id * 10_000): Song {
        val unsafe = Class.forName("sun.misc.Unsafe").getDeclaredField("theUnsafe").apply { isAccessible = true }.get(null)
        val song = unsafe.javaClass.getMethod("allocateInstance", Class::class.java).invoke(unsafe, Song::class.java) as Song
        mapOf(
            "id" to id, "title" to title, "artist" to artist, "durationMs" to ms,
            "displayName" to path.substringAfterLast('/'), "relativePath" to path.substringBeforeLast('/', "") + "/",
        ).forEach { (name, value) -> Song::class.java.getDeclaredField(name).apply { isAccessible = true }.set(song, value) }
        return song
    }

    private val one = song(1, "Music/Band/Album/01.mp3")
    private val two = song(2, "Music/Band/Album/02.mp3")
    private val other = song(3, "Music/Andere/Album/01.mp3")
    private val matcher = PlaylistMatcher(listOf(one, two, other))

    @Test fun findsRenamedAndRetaggedFiles() {
        val entry = PlaylistEntry(one)
        val renamed = song(1, "Music/Neu/Lied.mp3", ms = one.durationMs)
        assertEquals(1L, PlaylistMatcher(listOf(two, renamed)).find(entry)?.id)
        // Dateiname und Tags zugleich geändert: Die ID und die Länge genügen.
        val both = song(1, "Music/Neu/Lied.mp3", title = "Ganz neu", ms = one.durationMs)
        assertEquals(1L, PlaylistMatcher(listOf(two, both)).find(entry)?.id)
        // Danach ist der neue Stand gemerkt.
        val refreshed = listOf(LocalPlaylist("a", "A", listOf(entry))).refreshed(PlaylistMatcher(listOf(both)))
        assertEquals(PlaylistEntry(both), refreshed[0].entries[0])
    }

    @Test fun idFromAnotherDeviceDoesNotMatch() {
        val entry = PlaylistEntry(id = 2, path = "Musik/x.mp3", title = "Lied 1", artist = "band", durationMs = one.durationMs + 500)
        assertEquals(1L, matcher.find(entry)?.id)
        assertNull(matcher.find(PlaylistEntry(id = 2, path = "Musik/x.mp3", title = "Fremd", artist = "", durationMs = 1_000)))
    }

    @Test fun missingSongsStay() {
        val gone = PlaylistEntry(9, "Music/weg.mp3", "Weg", "", 1_000)
        assertEquals(listOf(gone), listOf(LocalPlaylist("a", "A", listOf(gone))).refreshed(matcher)[0].entries)
    }

    @Test fun fileKeepsEverything() {
        val lists = listOf(LocalPlaylist(LocalPlaylist.FAVORITES, "", listOf(PlaylistEntry(one))), LocalPlaylist("x", "„Zug“ / 1", listOf(PlaylistEntry(two), PlaylistEntry(two))))
        assertEquals(lists, PlaylistFile.fromJson(PlaylistFile.toJson(lists)))
        assertThrows(Exception::class.java) { PlaylistFile.fromJson("{\"version\":1,\"playl") }
        assertThrows(Exception::class.java) { PlaylistFile.fromJson("{}") }
    }

    @Test fun favoritesAreAlwaysFirst() {
        assertTrue(emptyList<LocalPlaylist>().withFavorites().single().isFavorites)
        val lists = listOf(LocalPlaylist("a", "A"), LocalPlaylist(LocalPlaylist.FAVORITES, "", listOf(PlaylistEntry(one)))).withFavorites()
        assertEquals(listOf(LocalPlaylist.FAVORITES, "a"), lists.map { it.id })
        assertEquals(1, lists[0].entries.size)
        assertEquals(2, lists.edit("a") { it + PlaylistEntry(one) + PlaylistEntry(one) }[1].entries.size)
    }

    @Test fun m3uIsWrittenRelativeToItsFolder() {
        val text = M3u.write(listOf(one, other), "Music/Band")
        assertEquals("#EXTM3U\n#EXTINF:190,Band - Lied 1\nAlbum/01.mp3\n#EXTINF:210,Band - Lied 3\n../Andere/Album/01.mp3\n", text)
        assertEquals("Music/Band/Album/01.mp3", M3u.read(M3u.write(listOf(one), null).toByteArray()).single().path)
        assertEquals("a.mp3", M3u.relative("Music/a.mp3", "Music"))
        assertEquals("./#1.mp3", M3u.write(listOf(song(4, "Music/#1.mp3")), "Music").trim().lines().last())
        // Ein Zeilenumbruch im Titel darf keine eigene Zeile werden.
        assertEquals(3, M3u.write(listOf(song(5, "Music/a.mp3", title = "a\nb")), null).trim().lines().size)
    }

    @Test fun m3uComesBack() {
        val songs = listOf(two, other, one)
        assertEquals(songs.map { it.id }, M3u.read(M3u.write(songs, "Playlists").toByteArray()).map { matcher.find(it)?.id })
    }

    @Test fun m3uFromOtherPrograms() {
        val text = "\uFEFF#EXTM3U\r\n#EXTINF:190,Band - Lied - live\r\nC:\\Musik\\Band\\Album\\01.mp3\r\n\r\n# Notiz\r\nfile:///home/x/Musik/Andere/Album/01.mp3\r\n"
        val lines = M3u.read(text.toByteArray())
        assertEquals(M3u.Line("C:/Musik/Band/Album/01.mp3", "Lied - live", "Band", 190_000), lines[0])
        assertEquals(listOf(1L, 3L), lines.map { matcher.find(it)?.id })
        assertEquals("///a b+c.mp3", M3u.read("file:///a%20b+c.mp3".toByteArray()).single().path)
        assertEquals("Für.mp3", M3u.read("Für.mp3".toByteArray(charset("windows-1252"))).single().path)
        assertEquals(0L, M3u.read("#EXTINF:-1,Radio\nhttp://x/y".toByteArray()).single().durationMs)
    }

    @Test fun ambiguousFileNamesAreNotGuessed() {
        assertNull(matcher.find(M3u.Line("/x/01.mp3")))
        assertEquals(2L, matcher.find(M3u.Line("/x/02.mp3"))?.id)
        assertEquals(3L, matcher.find(M3u.Line("/x/01.mp3", durationMs = 210_000))?.id)
        assertNull(matcher.find(M3u.Line("/x/02.mp3", "Etwas anderes", "Wer", 10_000)))
        assertEquals(2L, matcher.find(M3u.Line("/x/anders.flac", "Lied 2", "Band", 200_000))?.id)
        assertNull(matcher.find(M3u.Line("https://server/stream?id=1")))
    }
}
