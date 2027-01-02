package strawberrytag.android.server.sync

import org.json.JSONArray
import org.json.JSONObject

/** Die Inhalte, die sich mit dem eigenen Server abgleichen lassen. */
enum class ServerContent(val key: String) { Positions("positions"), Ratings("ratings"), Queue("queue"), Playlists("playlists") }

/** Inhalt einer Playlist, wie er hier zuletzt zu sehen war. [deletedMs] steht, wenn sie auf dem Server gelöscht wurde. */
data class PlaylistCopy(val id: String, val name: String, val ids: List<String>, val deletedMs: Long = 0)

/** Offene Änderung an einer Playlist: von [base] zu [mine]. */
data class PlaylistEdit(val base: List<String>, val mine: List<String>)

/**
 * Was der Abgleich zu einem Server und Benutzer weiß. Ein anderer Server oder Benutzer bekommt einen eigenen Stand,
 * offene Änderungen gehen deshalb nie an den falschen. Ohne Adresse, Benutzernamen und Passwort.
 * Darf aus jedem Thread verwendet werden; [write] bekommt den Stand nach jeder Änderung.
 */
class ServerSyncState(json: String?, private val write: (String) -> Unit) {
    private val active = HashSet<ServerContent>()
    /** ID auf dem Server nach Titel-Schlüssel, für gehörte Hörwerke. */
    private val trackIds = LinkedHashMap<String, String>()
    /** Zeit des zuletzt abgeglichenen Standes je Werk. */
    private val sent = LinkedHashMap<String, Long>()

    /** Noch nicht gesendete Sterne je Titel auf dem Server. */
    private val ratings = LinkedHashMap<String, Int>()

    private val edits = LinkedHashMap<String, PlaylistEdit>()
    private val copies = LinkedHashMap<String, PlaylistCopy>()
    /** Zuletzt selbst gesendete Warteschlange. */
    private var queueSent = ""
    /** Zeit der Warteschlange, die schon angeboten und angenommen oder abgelehnt wurde. */
    private var queueSeenMs = 0L

    init {
        val o = runCatching { JSONObject(json.orEmpty()) }.getOrDefault(JSONObject())
        o.optJSONArray("active").strings().forEach { key -> ServerContent.entries.firstOrNull { it.key == key }?.let(active::add) }
        o.optJSONObject("tracks")?.let { t -> t.keys().forEach { trackIds[it] = t.optString(it) } }
        o.optJSONObject("sent")?.let { t -> t.keys().forEach { sent[it] = t.optLong(it) } }
        o.optJSONObject("ratings")?.let { t -> t.keys().forEach { ratings[it] = t.optInt(it).coerceIn(0, 5) } }
        o.optJSONObject("edits")?.let { t ->
            t.keys().forEach { id -> t.optJSONObject(id)?.let { edits[id] = PlaylistEdit(it.optJSONArray("base").strings(), it.optJSONArray("mine").strings()) } }
        }
        o.optJSONObject("copies")?.let { t ->
            t.keys().forEach { id -> t.optJSONObject(id)?.let { copies[id] = PlaylistCopy(id, it.optString("name"), it.optJSONArray("ids").strings(), it.optLong("deleted")) } }
        }
        queueSent = o.optString("queue_sent")
        queueSeenMs = o.optLong("queue_seen")
    }

    private fun JSONArray?.strings(): List<String> = if (this == null) emptyList() else (0 until length()).map { optString(it) }

    private fun save() = write(
        JSONObject().put("version", 1).put("active", JSONArray(active.map { it.key })).put("tracks", JSONObject(trackIds as Map<*, *>)).put("sent", JSONObject(sent as Map<*, *>))
            .put("ratings", JSONObject(ratings as Map<*, *>))
            .put("edits", JSONObject().apply { edits.forEach { (id, e) -> put(id, JSONObject().put("base", JSONArray(e.base)).put("mine", JSONArray(e.mine))) } })
            .put("copies", JSONObject().apply { copies.forEach { (id, c) -> put(id, JSONObject().put("name", c.name).put("ids", JSONArray(c.ids)).put("deleted", c.deletedMs)) } })
            .put("queue_sent", queueSent).put("queue_seen", queueSeenMs).toString(),
    )

    private fun <K, V> LinkedHashMap<K, V>.putNewest(key: K, value: V) {
        remove(key)
        put(key, value)
        while (size > MAX_KEYS) remove(keys.first())
    }

    /** Nach der Vorschau bestätigt und eingeschaltet. */
    @Synchronized fun active(): Set<ServerContent> = active.toSet()

    @Synchronized fun setActive(content: ServerContent, on: Boolean) {
        if (if (on) active.add(content) else active.remove(content)) save()
    }

    @Synchronized fun trackId(key: String): String? = trackIds[key]

    @Synchronized fun rememberTrack(keys: List<String>, id: String) {
        val known = keys.filter { it.isNotEmpty() }
        if (known.all { trackIds[it] == id }) return
        known.forEach { trackIds.putNewest(it, id) }
        save()
    }

    @Synchronized fun sent(): Map<String, Long> = HashMap(sent)

    @Synchronized fun setSent(times: Map<String, Long>) {
        if (times.all { (work, time) -> sent[work] == time }) return
        times.forEach { (work, time) -> sent.putNewest(work, time) }
        save()
    }

    @Synchronized fun ratings(): Map<String, Int> = LinkedHashMap(ratings)

    @Synchronized fun setRating(id: String, stars: Int) {
        ratings.putNewest(id, stars)
        save()
    }

    /** Gesendet; eine inzwischen geänderte Bewertung bleibt offen. */
    @Synchronized fun ratingSent(id: String, stars: Int) {
        if (ratings.remove(id, stars)) save()
    }

    @Synchronized fun queueSent(): String = queueSent

    @Synchronized fun setQueueSent(signature: String) {
        queueSent = signature
        save()
    }

    @Synchronized fun queueSeenMs(): Long = queueSeenMs

    @Synchronized fun setQueueSeen(changedMs: Long) {
        queueSeenMs = changedMs
        save()
    }

    @Synchronized fun edits(): Map<String, PlaylistEdit> = LinkedHashMap(edits)

    /** Merkt sich den neuen Stand; der Ausgangspunkt bleibt der vor der ersten offenen Änderung. */
    @Synchronized fun editPlaylist(id: String, base: List<String>, mine: List<String>) {
        edits[id] = PlaylistEdit(edits[id]?.base ?: base, mine)
        save()
    }

    /** Ersetzt die offene Änderung, wenn sie noch [old] ist; ohne [new] ist sie erledigt. */
    @Synchronized fun replaceEdit(id: String, old: PlaylistEdit, new: PlaylistEdit?) {
        if (edits[id] != old) return
        if (new == null) edits.remove(id) else edits[id] = new
        save()
    }

    /** Merkt sich den Inhalt einer geöffneten Playlist, damit sie nach dem Löschen auf dem Server nicht ganz weg ist. */
    @Synchronized fun remember(copy: PlaylistCopy) {
        if (copies[copy.id] == copy) return
        copies.remove(copy.id)
        copies[copy.id] = copy
        while (copies.size > MAX_COPIES) copies.remove(copies.keys.first())
        save()
    }

    @Synchronized fun forgetCopy(id: String) {
        if (copies.remove(id) != null) save()
    }

    /** Nach einer vollständigen Liste: Was fehlt, gilt als gelöscht und bleibt noch 30 Tage. */
    @Synchronized fun playlistsSeen(ids: Set<String>, nowMs: Long) {
        val before = HashMap(copies)
        copies.values.toList().forEach { c ->
            when {
                c.id in ids -> if (c.deletedMs != 0L) copies[c.id] = c.copy(deletedMs = 0)
                c.deletedMs == 0L -> { copies[c.id] = c.copy(deletedMs = nowMs); edits.remove(c.id) }
                nowMs - c.deletedMs > KEEP_MS -> copies.remove(c.id)
            }
        }
        if (copies != before) save()
    }

    @Synchronized fun deletedPlaylists(): List<PlaylistCopy> = copies.values.filter { it.deletedMs != 0L && it.ids.isNotEmpty() }.sortedByDescending { it.deletedMs }

    private companion object {
        const val MAX_KEYS = 5_000
        const val MAX_COPIES = 200
        const val KEEP_MS = 30L * 24 * 60 * 60 * 1000
    }
}
