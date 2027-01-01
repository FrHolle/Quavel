package strawberrytag.android.data

import androidx.annotation.StringRes
import strawberrytag.android.R
import strawberrytag.android.sync.SongStats

/** Reihenfolge der Titelliste. Die Bibliothek liefert nach Name, das bleibt bei gleichen Werten erhalten. */
enum class SongSort(@get:StringRes val label: Int) {
    Name(R.string.sort_name), Played(R.string.sort_played), Added(R.string.sort_added), Artist(R.string.sort_artist),
    Rating(R.string.sort_rating), PlayCount(R.string.sort_play_count);

    /** [played]: wann ein Titel auf diesem Gerät zuletzt lief, nach ID, siehe [PlayHistory]. [stats] auch von anderen Geräten. */
    fun sort(songs: List<Song>, played: Map<Long, Long> = emptyMap(), stats: Map<Long, SongStats> = emptyMap()): List<Song> = when (this) {
        Name -> songs
        Played -> songs.highestFirst { maxOf(played[it.id] ?: 0, (stats[it.id]?.lastPlayed ?: 0) * 1000) }
        Added -> songs.highestFirst { it.dateAdded }
        Artist -> songs.byText { it.artist }
        Rating -> songs.highestFirst { ((stats[it.id]?.rating ?: 0.0) * 1000).toLong() }
        PlayCount -> songs.highestFirst { stats[it.id]?.plays ?: 0 }
    }
}

/** Reihenfolge der Alben; die Titel darin bleiben, wie sie sind. */
enum class AlbumSort(@get:StringRes val label: Int) {
    Name(R.string.sort_name), Added(R.string.sort_added), Year(R.string.sort_year), Artist(R.string.sort_artist);

    fun sort(albums: List<Album>): List<Album> = when (this) {
        Name -> albums
        Added -> albums.highestFirst { a -> a.songs.maxOfOrNull { it.dateAdded } ?: 0 }
        Year -> albums.highestFirst { it.year.toLong() }
        Artist -> albums.byText { it.artist }
    }
}

/** Höchster Wert zuerst, fehlende (0) am Ende; bei gleichen Werten bleibt die Reihenfolge. */
internal fun <T> List<T>.highestFirst(value: (T) -> Long): List<T> = map { it to value(it) }.sortedByDescending { it.second }.map { it.first }

/** Nach Text ohne Groß- und Kleinschreibung, leere am Ende; bei gleichen Werten bleibt die Reihenfolge. */
internal fun <T> List<T>.byText(value: (T) -> String): List<T> =
    sortedWith(compareBy<T> { value(it).isBlank() }.thenBy(String.CASE_INSENSITIVE_ORDER) { value(it) })
