package strawberrytag.android.data

/** Reihenfolge der Titelliste. Die Bibliothek liefert nach Name, das bleibt bei gleichen Werten erhalten. */
enum class SongSort(val label: String) {
    Name("Name"), Added("Zuletzt hinzugefügt"), Artist("Interpret");

    fun sort(songs: List<Song>): List<Song> = when (this) {
        Name -> songs
        Added -> songs.highestFirst { it.dateAdded }
        Artist -> songs.byText { it.artist }
    }
}

/** Reihenfolge der Alben; die Titel darin bleiben, wie sie sind. */
enum class AlbumSort(val label: String) {
    Name("Name"), Added("Zuletzt hinzugefügt"), Year("Jahr, neueste zuerst"), Artist("Interpret");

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
