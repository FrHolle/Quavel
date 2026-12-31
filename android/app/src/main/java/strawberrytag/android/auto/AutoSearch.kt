package strawberrytag.android.auto

import java.text.Normalizer
import java.util.Locale
import strawberrytag.android.R
import strawberrytag.android.UiText

/** Suche in einem Stand der Bibliothek, für das Suchfeld in Android Auto und für Sprachbefehle. */
class AutoSearch(private val tree: AutoTree) {
    /** Arten in der Reihenfolge, in der sie bei gleich guten Treffern gelten. */
    enum class Kind(val title: Int) {
        Work(R.string.spoken_word), Playlist(R.string.tab_playlists), Album(R.string.tab_albums), Artist(R.string.tab_artists),
        Song(R.string.tab_songs), Genre(R.string.tab_genres),
    }

    private class Hit(val kind: Kind, val rank: Int, val entry: () -> AutoEntry, val start: () -> AutoStart?)

    /** Treffer zum Anzeigen, nach Art gruppiert; die Art mit dem besten Treffer steht oben. */
    fun entries(query: String): List<AutoEntry> =
        hits(query).groupBy { it.kind }.flatMap { (kind, hits) ->
            hits.take(if (kind == Kind.Song) MAX_SONGS else MAX_PER_KIND).map { it.entry().copy(group = UiText.Res(kind.title)) }
        }

    /**
     * Was „Spiele …“ abspielt; null, wenn nichts passt. [wanted] ist die Art, falls der Sprachbefehl sie nennt:
     * Sie geht vor, sonst zählt der beste Treffer.
     */
    fun start(query: String, wanted: Kind? = null): AutoStart? {
        val hits = hits(query)
        return (hits.firstOrNull { it.kind == wanted } ?: hits.firstOrNull())?.start?.invoke()
    }

    /** Beste zuerst; bei gleichem Rang bleibt die Reihenfolge der Arten und der Bibliothek. */
    private fun hits(query: String): List<Hit> {
        val words = words(query)
        if (words.isEmpty()) return emptyList()
        val library = tree.library
        val hits = ArrayList<Hit>()
        fun add(kind: Kind, name: String, more: String, entry: () -> AutoEntry, start: () -> AutoStart?) {
            val rank = rank(words, name, more)
            if (rank > 0) hits += Hit(kind, rank, entry, start)
        }
        tree.works.forEach { work ->
            val id = tree.workId(work)
            add(Kind.Work, work.title, work.artist, { tree.workEntry(work) }) { tree.start(AutoId.of(AutoId.RESUME, id)) }
        }
        tree.playlists.forEach { list ->
            val name = (list.title as? UiText.Raw)?.value ?: return@forEach
            add(Kind.Playlist, name, "", { tree.playlistEntry(list) }) { AutoStart(list.songs, 0) }
        }
        library.albums.forEach { add(Kind.Album, it.title, it.artist, { tree.albumEntry(it) }) { AutoStart(it.songs, 0) } }
        library.artists.forEach { add(Kind.Artist, it.name, "", { tree.artistEntry(it) }) { AutoStart(it.songs, 0, shuffle = true) } }
        library.songs.forEach { song ->
            val source = listOf(AutoId.ALBUM, song.albumId.toString())
            // Danach geht es mit dem Album weiter.
            add(Kind.Song, song.title, "${song.artist} ${song.album}", { tree.songEntry(source, song) }) {
                tree.start(tree.songEntry(source, song).id) ?: AutoStart(listOf(song), 0)
            }
        }
        library.genres.forEach { add(Kind.Genre, it.name, "", { tree.genreEntry(it) }) { AutoStart(it.songs, 0, shuffle = true) } }
        return hits.sortedWith(compareBy({ -it.rank }, { it.kind.ordinal }))
    }

    companion object {
        private const val MAX_PER_KIND = 10
        private const val MAX_SONGS = 30
        private val marks = Regex("\\p{M}+")
        private val separators = Regex("[^\\p{L}\\p{N}]+")

        /** Verbinden im Sprachbefehl nur Titel und Interpret: „Lied von Band“. */
        private val fillers = setOf("von", "by", "mit", "with", "aus", "from")

        /** Klein, ohne Akzente und Satzzeichen, damit „Beyonce“ auch „Beyoncé“ findet. */
        internal fun words(text: String): List<String> =
            marks.replace(Normalizer.normalize(text, Normalizer.Form.NFKD), "").lowercase(Locale.ROOT).split(separators).filter { it.isNotEmpty() }

        /** 0 ohne Treffer; 5: gleicher Name, 4: Name beginnt so, 3: alle Wörter im Namen, 2: Name und Interpret oder Album, 1: ohne Füllwörter. */
        internal fun rank(query: List<String>, name: String, more: String): Int {
            val names = words(name)
            if (names.isEmpty()) return 0
            if (names == query) return 5
            if (names.size > query.size && names.subList(0, query.size) == query) return 4
            if (query.allIn(names)) return 3
            val all = names + words(more)
            if (query.any { it in names } || query.any { q -> names.any { it.startsWith(q) } }) {
                if (query.allIn(all)) return 2
                val short = query.filterNot { it in fillers }
                if (short.isNotEmpty() && short.size < query.size && short.allIn(all)) return 1
            }
            return 0
        }

        private fun List<String>.allIn(words: List<String>) = all { q -> words.any { it.startsWith(q) } }
    }
}
