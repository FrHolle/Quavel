package strawberrytag.android.server.sync

import org.json.JSONArray
import org.json.JSONObject

/** Die Inhalte, die sich mit dem eigenen Server abgleichen lassen. */
enum class ServerContent(val key: String) { Positions("positions"), Ratings("ratings"), Queue("queue"), Playlists("playlists") }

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

    init {
        val o = runCatching { JSONObject(json.orEmpty()) }.getOrDefault(JSONObject())
        o.optJSONArray("active").strings().forEach { key -> ServerContent.entries.firstOrNull { it.key == key }?.let(active::add) }
        o.optJSONObject("tracks")?.let { t -> t.keys().forEach { trackIds[it] = t.optString(it) } }
        o.optJSONObject("sent")?.let { t -> t.keys().forEach { sent[it] = t.optLong(it) } }
        o.optJSONObject("ratings")?.let { t -> t.keys().forEach { ratings[it] = t.optInt(it).coerceIn(0, 5) } }
    }

    private fun JSONArray?.strings(): List<String> = if (this == null) emptyList() else (0 until length()).map { optString(it) }

    private fun save() = write(
        JSONObject().put("version", 1).put("active", JSONArray(active.map { it.key })).put("tracks", JSONObject(trackIds as Map<*, *>)).put("sent", JSONObject(sent as Map<*, *>))
            .put("ratings", JSONObject(ratings as Map<*, *>)).toString(),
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

    private companion object { const val MAX_KEYS = 5_000 }
}
