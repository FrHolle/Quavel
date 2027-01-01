package strawberrytag.android.data

import java.util.Locale
import java.util.UUID
import kotlin.math.abs
import org.json.JSONArray
import org.json.JSONObject
import strawberrytag.android.sync.PlaylistRegister

/**
 * Ein Titel in einer Playlist. Gemerkt ist mehr als die ID, damit er nach dem Umbenennen, dem Bearbeiten der Tags
 * oder auf einem anderen Gerät wieder zu finden ist, siehe [PlaylistMatcher].
 */
data class PlaylistEntry(
    val id: Long,
    /** Ordner und Dateiname ab dem Speicher, z. B. `Music/Band/Lied.mp3`. */
    val path: String,
    val title: String,
    val artist: String,
    val durationMs: Long,
    /** Eine UUID, mit der andere Geräte den Eintrag nennen; [PlaylistStore] füllt sie aus. */
    val uid: String = "",
) {
    constructor(song: Song) : this(song.id, song.path, song.title, song.artist, song.durationMs)
}

val Song.path: String get() = relativePath + displayName

data class LocalPlaylist(val id: String, val name: String, val entries: List<PlaylistEntry> = emptyList()) {
    /** Die Favoriten sind eine Playlist mit fester Kennung und ohne eigenen Namen. */
    val isFavorites: Boolean get() = id == FAVORITES

    companion object {
        const val FAVORITES = "favorites"
    }
}

/** Findet die Titel zu Einträgen von Playlists in einem Stand der Bibliothek. */
class PlaylistMatcher(private val songs: List<Song>) {
    private val byPath by lazy { songs.associateBy { it.path } }
    private val byId by lazy { songs.associateBy { it.id } }
    private val byText by lazy { songs.groupBy { textKey(it.title, it.artist) } }
    private val byFileName by lazy { songs.groupBy { it.displayName.lowercase(Locale.ROOT) } }

    /**
     * Zuerst zählt der Pfad, dann die ID zusammen mit der Länge: Umbenennen und neue Tags lassen beides gleich,
     * auf einem anderen Gerät gehört die ID zu einem anderen Titel. Zuletzt Titel, Interpret und Länge.
     */
    fun find(entry: PlaylistEntry): Song? {
        byPath[entry.path]?.let { return it }
        val sameId = byId[entry.id]?.takeIf { near(it, entry.durationMs) }
        if (sameId != null && textKey(sameId.title, sameId.artist) == textKey(entry.title, entry.artist)) return sameId
        return byText(entry.title, entry.artist, entry.durationMs) ?: sameId
    }

    /** Titel zu einer Zeile einer M3U-Datei, deren Pfade von einem anderen Gerät stammen können. */
    fun find(line: M3u.Line): Song? {
        val parts = line.path.lowercase(Locale.ROOT).split('/').filter { it.isNotEmpty() && it != "." && it != ".." }
        val name = parts.lastOrNull() ?: return null
        val best = byFileName[name].orEmpty()
            .map { it to commonEnd(parts, it.path.lowercase(Locale.ROOT).split('/')) }
            .groupBy { it.second }.maxByOrNull { it.key }
        if (best != null) {
            val candidates = best.value.map { it.first }
            candidates.firstOrNull { line.durationMs > 0 && near(it, line.durationMs) }?.let { return it }
            // Nur der Dateiname gleicht sich: „01.mp3“ gibt es überall, deshalb muss er dann eindeutig sein.
            if (best.key > 1 || (line.durationMs <= 0 && candidates.size == 1)) return candidates.first()
        }
        return if (line.title.isBlank()) null else byText(line.title, line.artist, line.durationMs)
    }

    private fun byText(title: String, artist: String, durationMs: Long): Song? =
        if (title.isBlank() || durationMs <= 0) null else byText[textKey(title, artist)]?.firstOrNull { near(it, durationMs) }

    private fun near(song: Song, durationMs: Long) = abs(song.durationMs - durationMs) <= 2_000

    private fun textKey(title: String, artist: String) = "${title.trim()}\n${artist.trim()}".lowercase(Locale.ROOT)

    private fun commonEnd(a: List<String>, b: List<String>): Int = a.asReversed().zip(b.asReversed()).takeWhile { it.first == it.second }.size
}

/** Änderungen an der Liste der Playlists; die Favoriten stehen immer zuerst. */
object PlaylistEdits {
    fun List<LocalPlaylist>.edit(id: String, change: (List<PlaylistEntry>) -> List<PlaylistEntry>): List<LocalPlaylist> =
        map { if (it.id == id) it.copy(entries = change(it.entries).take(MAX_ENTRIES)) else it }

    /** Setzt die Favoriten an den Anfang und legt sie an, wenn sie fehlen. */
    fun List<LocalPlaylist>.withFavorites(): List<LocalPlaylist> =
        listOf(firstOrNull { it.isFavorites } ?: LocalPlaylist(LocalPlaylist.FAVORITES, "")) + filterNot { it.isFavorites }

    /** Gefundene Titel auf den Stand der Bibliothek bringen, damit auch die nächste Änderung wieder zu finden ist; fehlende bleiben. */
    fun List<LocalPlaylist>.refreshed(matcher: PlaylistMatcher): List<LocalPlaylist> =
        map { list -> list.copy(entries = list.entries.map { entry -> matcher.find(entry)?.let { PlaylistEntry(it).copy(uid = entry.uid) } ?: entry }) }

    /** Gibt Einträgen ohne eigene Kennung eine neue, auch wenn zwei dieselbe haben. */
    fun List<LocalPlaylist>.withIds(): List<LocalPlaylist> {
        val used = HashSet<String>()
        return map { list ->
            val entries = list.entries.map { if (PlaylistRegister.isValidId(it.uid) && used.add(it.uid)) it else it.copy(uid = UUID.randomUUID().toString().also(used::add)) }
            if (entries == list.entries) list else list.copy(entries = entries)
        }
    }

    const val MAX_ENTRIES = 20_000
}

/** Format der Datei mit den Playlists. */
object PlaylistFile {
    fun toJson(lists: List<LocalPlaylist>): String = JSONObject().put("version", 1).put(
        "playlists",
        JSONArray(lists.map { list ->
            JSONObject().put("id", list.id).put("name", list.name).put(
                "songs",
                JSONArray(list.entries.map {
                    JSONObject().put("id", it.id).put("path", it.path).put("title", it.title).put("artist", it.artist).put("ms", it.durationMs).put("uid", it.uid)
                }),
            )
        }),
    ).toString()

    /** Wirft bei einer unlesbaren Datei, damit sie nicht als leer gilt und überschrieben wird. */
    fun fromJson(json: String): List<LocalPlaylist> {
        val lists = JSONObject(json).getJSONArray("playlists")
        return (0 until lists.length()).map { i ->
            val list = lists.getJSONObject(i)
            val songs = list.getJSONArray("songs")
            LocalPlaylist(
                list.getString("id"), list.optString("name"),
                (0 until songs.length()).map { k ->
                    songs.getJSONObject(k).run { PlaylistEntry(optLong("id"), optString("path"), optString("title"), optString("artist"), optLong("ms"), optString("uid")) }
                },
            )
        }.distinctBy { it.id }
    }
}
