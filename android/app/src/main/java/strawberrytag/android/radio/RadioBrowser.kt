package strawberrytag.android.radio

import java.net.URLEncoder
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import org.json.JSONArray
import org.json.JSONObject

/**
 * Freies Senderverzeichnis https://www.radio-browser.info, ohne Anmeldung. Gesendet werden nur Suchwort, Land und
 * Stichwort. Die Server wechseln, deshalb kommt ihre Liste vom Verzeichnis selbst; antwortet einer nicht, ist der nächste dran.
 */
class RadioBrowser(
    private val fetch: suspend (String) -> String = RadioHttp::json,
    private val shuffle: (List<String>) -> List<String> = { it.shuffled() },
) {
    /** [nextOffset] ist null, wenn nichts mehr folgt. */
    data class Page(val stations: List<RadioStation>, val nextOffset: Int?)

    private val lock = Mutex()
    private var servers = emptyList<String>()

    /** Beliebteste zuerst. [country] ist ein Ländercode aus zwei Buchstaben. */
    suspend fun search(name: String, country: String = "", tag: String = "", offset: Int = 0): Page {
        val query = buildList {
            if (name.isNotBlank()) add("name" to name.trim())
            if (country.isNotBlank()) add("countrycode" to country.trim().uppercase(java.util.Locale.ROOT))
            if (tag.isNotBlank()) add("tag" to tag.trim())
        }
        // Ohne Eingabe wird nicht gesucht.
        if (query.isEmpty()) return Page(emptyList(), null)
        val params = query + listOf(
            "hidebroken" to "true", "order" to "clickcount", "reverse" to "true",
            "offset" to offset.toString(), "limit" to PAGE_SIZE.toString(),
        )
        val path = "/json/stations/search?" + params.joinToString("&") { (k, v) -> "$k=${URLEncoder.encode(v, "UTF-8")}" }
        return ask(path) { body ->
            val array = JSONArray(body)
            Page(parse(array), if (array.length() >= PAGE_SIZE) offset + PAGE_SIZE else null)
        }
    }

    /** Meldet einen gestarteten Sender, das bestimmt die Reihenfolge im Verzeichnis. Fehler sind ohne Folgen. */
    suspend fun reportStart(station: RadioStation) {
        if (station.source != RadioStation.Source.BROWSER) return
        val uuid = station.id.removePrefix(ID_PREFIX)
        if (!UUID.matches(uuid)) return
        try {
            ask("/json/url/$uuid") { }
        } catch (e: CancellationException) {
            throw e
        } catch (_: Exception) {
        }
    }

    private suspend fun <T> ask(path: String, parse: (String) -> T): T {
        var last = RadioException(RadioException.Reason.UNREACHABLE)
        for (server in servers().take(MAX_ATTEMPTS)) {
            try {
                return parse(fetch("https://$server$path")).also { prefer(server) }
            } catch (e: RadioException) {
                last = e
            } catch (_: org.json.JSONException) {
                last = RadioException(RadioException.Reason.BAD_RESPONSE)
            } catch (_: StackOverflowError) {
                // org.json liest verschachtelte Werte ohne Grenze für die Tiefe.
                last = RadioException(RadioException.Reason.BAD_RESPONSE)
            }
        }
        // Beim nächsten Mal die Liste neu holen.
        lock.withLock { servers = emptyList() }
        throw last
    }

    private suspend fun servers(): List<String> = lock.withLock {
        if (servers.isEmpty()) {
            val names = try { parseServers(fetch("https://$ALL_SERVERS/json/servers")) } catch (_: org.json.JSONException) { emptyList() } catch (_: StackOverflowError) { emptyList() }
            if (names.isEmpty()) throw RadioException(RadioException.Reason.BAD_RESPONSE)
            servers = shuffle(names)
        }
        servers
    }

    /** Wer geantwortet hat, kommt zuerst; so wird ein toter Server nicht bei jeder Suche neu versucht. */
    private suspend fun prefer(server: String) = lock.withLock {
        if (servers.firstOrNull() != server) servers = listOf(server) + (servers - server)
    }

    companion object {
        const val PAGE_SIZE = 50
        private const val MAX_ATTEMPTS = 3
        private const val DOMAIN = ".api.radio-browser.info"
        private const val ALL_SERVERS = "all$DOMAIN"
        private const val ID_PREFIX = "rb-"
        private val UUID = Regex("[0-9a-fA-F]{8}(-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}")
        private val SERVER = Regex("[a-z0-9-]+" + Regex.escape(DOMAIN))

        /** Dieser Anbieter erlaubt keine Wiedergabe in fremden Programmen, deshalb fehlen seine Sender in der Suche. */
        private const val EXCLUDED_HOST = "somafm.com"
        private val EXCLUDED_NAME = Regex("^\\W*soma\\s?fm\\b", RegexOption.IGNORE_CASE)

        /** Nur Server des Verzeichnisses selbst, jeder einmal (er steht je IP-Adresse in der Liste). */
        internal fun parseServers(body: String): List<String> {
            val array = JSONArray(body)
            return (0 until array.length()).mapNotNull { array.optJSONObject(it)?.text("name")?.lowercase() }.filter(SERVER::matches).distinct()
        }

        internal fun parse(array: JSONArray): List<RadioStation> =
            (0 until array.length()).mapNotNull { i -> array.optJSONObject(i)?.let(::station) }.distinctBy { it.url }

        private fun station(o: JSONObject): RadioStation? {
            val uuid = o.text("stationuuid").takeIf(UUID::matches) ?: return null
            val name = RadioStation.cleanName(o.text("name")).ifEmpty { return null }
            if (EXCLUDED_NAME.containsMatchIn(name) || listOf("url", "url_resolved", "homepage").any { excluded(o.text(it)) }) return null
            // url_resolved ist die Adresse hinter Weiterleitungen und Senderdateien.
            val address = StreamAddress.parse(o.text("url_resolved")) ?: StreamAddress.parse(o.text("url")) ?: return null
            // Fremde Einträge führen nicht ins eigene Netz; eigene Sender dürfen das.
            if (address.isStationFile || address.isLocal) return null
            return RadioStation(
                id = ID_PREFIX + uuid.lowercase(),
                name = name,
                url = address.url,
                source = RadioStation.Source.BROWSER,
                upgraded = address.upgraded,
                hls = o.optInt("hls") == 1 || address.isHls,
                homepage = webAddress(o.text("homepage")),
                image = webAddress(o.text("favicon"), allowLocal = false),
                // „UNKNOWN“ heißt, dass die Prüfung nichts erkannt hat.
                codec = oneLine(o.text("codec"), 20).takeIf { !it.equals("UNKNOWN", ignoreCase = true) }.orEmpty(),
                bitrate = o.optInt("bitrate").coerceIn(0, 10_000),
                country = o.text("countrycode").uppercase(java.util.Locale.ROOT).takeIf { it.length == 2 }.orEmpty(),
                tags = o.text("tags").split(',').map { oneLine(it, 40) }.filter { it.isNotEmpty() }.distinct().take(5),
            )
        }

        private fun excluded(url: String): Boolean =
            StreamAddress.parse(url)?.host.orEmpty().let { it == EXCLUDED_HOST || it.endsWith(".$EXCLUDED_HOST") }
    }
}

/** Eine https-Adresse oder leer. */
internal fun webAddress(text: String, allowLocal: Boolean = true): String =
    text.takeIf { it.startsWith("http", ignoreCase = true) }?.let(StreamAddress::parse)?.takeIf { allowLocal || !it.isLocal }?.url.orEmpty()

/** Wie optString, aber leer statt „null“ bei einem JSON-null. */
internal fun JSONObject.text(name: String): String = if (isNull(name)) "" else optString(name).trim()
