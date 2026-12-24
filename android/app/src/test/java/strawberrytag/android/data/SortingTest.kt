package strawberrytag.android.data

import org.junit.Assert.assertEquals
import org.junit.Test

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
}
