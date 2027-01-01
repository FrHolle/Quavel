package strawberrytag.android.data

import org.junit.Assert.assertEquals
import org.junit.Test
import strawberrytag.android.sync.SongStats
import strawberrytag.android.ui.GroupKind
import strawberrytag.android.ui.groupSongs
import strawberrytag.android.ui.halfStars
import strawberrytag.android.ui.ratingAfterTap

class SortingTest {
    private fun album(title: String, artist: String = "", year: Int = 0) = Album(title.hashCode().toLong(), title, artist, year, emptyList())

    // Nach Name sortiert, wie die Bibliothek liefert.
    private val albums = listOf(album("Alt", "beta", 1990), album("Blau", "", 2020), album("Chor", "Alpha"), album("Dur", "Beta", 2020), album("Ende", "alpha", 1990))

    private fun titles(sort: AlbumSort) = sort.sort(albums).joinToString(" ") { it.title }

    @Test fun nameKeepsTheOrderOfTheLibrary() = assertEquals(albums, AlbumSort.Name.sort(albums))

    @Test fun yearNewestFirstMissingLast() = assertEquals("Blau Dur Alt Ende Chor", titles(AlbumSort.Year))

    @Test fun artistIgnoresCaseMissingLast() = assertEquals("Chor Ende Alt Dur Blau", titles(AlbumSort.Artist))

    @Test fun addedKeepsNamesForEqualValues() {
        val songs = listOf("a" to 5L, "b" to 0L, "c" to 9L, "d" to 5L)
        assertEquals(listOf("c", "a", "d", "b"), songs.highestFirst { it.second }.map { it.first })
        // Ohne Titel hat ein Album kein Datum.
        assertEquals(albums, AlbumSort.Added.sort(albums))
    }

    /** Ohne Konstruktor angelegt: `Uri` gibt es in Unit-Tests nur als Attrappe. */
    private fun song(fileName: String, disc: Int, track: Int, album: String = "Buch"): Song {
        val unsafe = Class.forName("sun.misc.Unsafe").getDeclaredField("theUnsafe").apply { isAccessible = true }.get(null)
        val song = unsafe.javaClass.getMethod("allocateInstance", Class::class.java).invoke(unsafe, Song::class.java) as Song
        mapOf("id" to fileName.hashCode().toLong(), "displayName" to fileName, "album" to album, "disc" to disc, "track" to track)
            .forEach { (name, value) -> Song::class.java.getDeclaredField(name).apply { isAccessible = true }.set(song, value) }
        return song
    }

    @Test fun ratingAndPlaysHighestFirst() {
        val songs = listOf("a", "b", "c").map { song(it, 1, 1) }
        val stats = mapOf(songs[1].id to SongStats(0.5, 1, 200), songs[2].id to SongStats(0.4, 7, 100))
        fun order(sort: SongSort, played: Map<Long, Long> = emptyMap()) = sort.sort(songs, played, stats).joinToString("") { it.displayName }
        assertEquals("bca", order(SongSort.Rating))
        assertEquals("cba", order(SongSort.PlayCount))
        assertEquals("abc", order(SongSort.Played, mapOf(songs[0].id to 300_000L)))
    }

    @Test fun stars() {
        assertEquals(listOf(0, 7, 10), listOf(0.0, 0.7, 1.0).map(::halfStars))
        assertEquals(listOf(0.8, 0.0, 0.8), listOf(0.7, 0.8, 1.0).map { ratingAfterTap(it, 4) })
    }

    private fun names(vararg songs: Song) = sortedInFolder(songs.toList()).joinToString(" ") { it.displayName }

    @Test fun folderWithOneAlbumFollowsDiscAndTrack() =
        assertEquals("01 A 02 B 01 C 02 D", names(song("01 C", 2, 1), song("01 A", 1, 1), song("02 D", 2, 2), song("02 B", 1, 2)))

    @Test fun folderKeepsFileNamesWithoutUniqueNumbers() {
        // Titel ohne Nummer, doppelte Nummern ohne CD-Angabe, mehrere Alben und Titel ohne Album.
        assertEquals("a b", names(song("b", 1, 1), song("a", 1, 0)))
        assertEquals("a b c", names(song("c", 0, 1), song("b", 0, 1), song("a", 0, 2)))
        assertEquals("a b", names(song("b", 1, 1), song("a", 1, 2, album = "Anderes")))
        assertEquals("a b", names(song("b", 1, 1, album = ""), song("a", 1, 2, album = "")))
    }

    @Test fun openFolderKeepsItsOrder() {
        // Die Bibliothek ist nach Titel sortiert, „Kapitel 10“ steht dort vor „Kapitel 2“.
        val byTitle = listOf(song("Kapitel 10", 2, 1), song("Kapitel 2", 1, 2), song("Kapitel 1", 1, 1))
        val group = Group("Buch", sortedInFolder(byTitle))
        fun names(kind: GroupKind, library: List<Song>) = groupSongs(kind, group, LibrarySnapshot(library)).map { it.displayName }
        assertEquals(listOf("Kapitel 1", "Kapitel 2", "Kapitel 10"), names(GroupKind.Folder, byTitle + song("Anderer", 1, 1)))
        assertEquals(listOf("Kapitel 10", "Kapitel 2", "Kapitel 1"), names(GroupKind.Genre, byTitle))
        // Ist kein Titel mehr da, bleibt die Seite, wie sie war.
        assertEquals(listOf("Kapitel 1", "Kapitel 2", "Kapitel 10"), names(GroupKind.Folder, emptyList()))
    }
}
