package strawberrytag.android.radio

import org.json.JSONArray
import org.json.JSONException
import org.json.JSONObject
import strawberrytag.android.server.ServerAccess

/** Gemerkte Sender: eigene Adressen und Favoriten. Ein eigener Sender bleibt auch ohne Herz in der Liste. */
data class RadioList(val saved: List<Saved> = emptyList()) {
    data class Saved(val station: RadioStation, val favorite: Boolean)

    val favorites: List<RadioStation> get() = saved.filter { it.favorite }.map { it.station }
    val own: List<RadioStation> get() = saved.map { it.station }.filter { it.source == RadioStation.Source.OWN }

    fun find(id: String): RadioStation? = saved.firstOrNull { it.station.id == id }?.station

    /** Derselbe Sender kann aus Verzeichnis, Server und eigener Adresse kommen, deshalb zählt auch die Adresse. */
    fun isFavorite(station: RadioStation): Boolean = saved.any { it.favorite && it.matches(station) }

    fun withFavorite(station: RadioStation, favorite: Boolean): RadioList = when {
        saved.any { it.matches(station) } -> copy(
            saved = saved.map { if (it.matches(station)) it.copy(favorite = favorite) else it }
                .filter { it.favorite || it.station.source == RadioStation.Source.OWN },
        )
        favorite && saved.size < MAX -> copy(saved = saved + Saved(station, true))
        else -> this
    }

    /** Neuer eigener Sender oder geänderter mit derselben Kennung. */
    fun withOwn(station: RadioStation): RadioList = when {
        saved.any { it.station.id == station.id } -> copy(saved = saved.map { if (it.station.id == station.id) it.copy(station = station) else it })
        saved.size < MAX -> copy(saved = saved + Saved(station, false))
        else -> this
    }

    /** Neue eigene Sender aus einer Datei. Schon vorhandene Adressen bleiben, wie sie sind. */
    fun withImported(stations: List<RadioStation>): RadioList {
        val known = saved.mapTo(HashSet()) { it.station.url }
        val new = stations.filter { known.add(it.url) }.take((MAX - saved.size).coerceAtLeast(0))
        return if (new.isEmpty()) this else copy(saved = saved + new.map { Saved(it, false) })
    }

    /** Sender aus einer Sicherung dazunehmen. Vorhandene bleiben, ein Herz aus der Sicherung kommt dazu. */
    fun withBackup(other: RadioList): RadioList = other.saved.fold(this) { list, new ->
        when {
            list.saved.any { it.matches(new.station) } -> if (new.favorite) list.withFavorite(new.station, true) else list
            list.saved.size < MAX -> list.copy(saved = list.saved + new)
            else -> list
        }
    }

    fun without(id: String): RadioList = copy(saved = saved.filterNot { it.station.id == id })

    private fun Saved.matches(other: RadioStation) = station.id == other.id || station.url == other.url

    fun toJson(): String = JSONObject().put("version", VERSION).put("stations", JSONArray().apply {
        for ((station, favorite) in saved) put(station.toJson().put("favorite", favorite))
    }).toString()

    companion object {
        const val MAX = 1000
        private const val VERSION = 1

        /** Einzelne unbrauchbare Einträge fallen weg, eine unlesbare Datei ist ein Fehler. */
        fun fromJson(text: String): RadioList {
            val root = JSONObject(text)
            if (root.optInt("version") != VERSION) throw JSONException("Unbekannte Fassung")
            val array = root.getJSONArray("stations")
            return RadioList(
                (0 until array.length()).mapNotNull { i ->
                    val o = array.optJSONObject(i) ?: return@mapNotNull null
                    stationFromJson(o)?.let { Saved(it, o.optBoolean("favorite")) }
                }.filter { it.favorite || it.station.source == RadioStation.Source.OWN }.distinctBy { it.station.id }.take(MAX),
            )
        }
    }
}

/** Auch für die gespeicherte Warteschlange. */
internal fun RadioStation.toJson(): JSONObject = JSONObject()
    .put("id", id).put("name", name).put("url", url).put("source", source.key).put("upgraded", upgraded).put("hls", hls)
    .put("homepage", homepage).put("image", image).put("codec", codec).put("bitrate", bitrate).put("country", country)
    .put("tags", JSONArray(tags))

internal fun stationFromJson(o: JSONObject): RadioStation? {
    val id = o.text("id").ifEmpty { return null }
    val address = StreamAddress.parse(o.text("url")) ?: return null
    // Nur fremde Einträge aus dem Verzeichnis dürfen nicht ins eigene Netz führen. Eigene, importierte und vom eigenen Server
    // gelieferte Sender dürfen es: Dort kann ein Sender im Heimnetz laufen, und Zugangsdaten gehen nie mit.
    if (o.text("source") == RadioStation.Source.BROWSER.key && address.isLocal) return null
    val source = RadioStation.Source.entries.firstOrNull { it.key == o.text("source") } ?: return null
    val tags = o.optJSONArray("tags")
    return RadioStation(
        id = id,
        name = RadioStation.cleanName(o.text("name")).ifEmpty { address.host },
        url = address.url,
        source = source,
        upgraded = o.optBoolean("upgraded"),
        hls = o.optBoolean("hls"),
        homepage = webAddress(o.text("homepage")),
        // Beim Sender vom eigenen Server die Kennung des Bildes dort, ohne Zugangsdaten.
        image = o.text("image").takeIf { it.startsWith("https://") || (source == RadioStation.Source.SERVER && it.startsWith("${ServerAccess.SCHEME}://")) }.orEmpty(),
        codec = oneLine(o.text("codec"), 20),
        bitrate = o.optInt("bitrate").coerceIn(0, 10_000),
        country = RadioStation.countryCode(o.text("country")),
        tags = (0 until (tags?.length() ?: 0).coerceAtMost(5)).map { oneLine(tags!!.optString(it), 40) },
    )
}
