package strawberrytag.android.tagging

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import org.json.JSONObject
import strawberrytag.android.BuildConfig
import strawberrytag.android.R
import strawberrytag.android.TextException
import strawberrytag.android.data.ImageData
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder

data class MbRelease(
    val id: String,
    val title: String,
    val artist: String,
    val date: String,
    val country: String,
    val format: String,
    val trackCount: Int,
    val label: String,
)

data class MbTrack(val disc: Int, val position: Int, val title: String, val artist: String, val lengthMs: Long, val recordingId: String = "")

data class MbReleaseDetail(val release: MbRelease, val tracks: List<MbTrack>, val discCount: Int)

/**
 * MusicBrainz ohne Anmeldung, gedrosselt auf eine Anfrage pro Sekunde wie am Desktop.
 * Es wird nur gesendet, was man sucht (Interpret, Album oder Titel), keine Gerätedaten.
 * MusicBrainz verlangt im User-Agent eine Kontaktangabe, sonst kommt 503;
 * dafür steht dort die öffentliche Projektadresse.
 */
object MusicBrainz {
    private const val BASE = "https://musicbrainz.org/ws/2"
    private const val MAX_JSON = 4 * 1024 * 1024
    private val USER_AGENT = "QuavelAndroid/${BuildConfig.VERSION_NAME} ( https://github.com/FrHolle/Quavel )"
    private val mutex = Mutex()
    private var last = 0L

    private suspend fun get(url: String): JSONObject = mutex.withLock {
        // 503 heißt bei MusicBrainz meist „zu viele Anfragen“: bis zu zweimal mit längerer Pause wiederholen.
        var attempt = 0
        while (true) {
            val wait = 1100L * (1 shl attempt) - (System.currentTimeMillis() - last)
            if (wait > 0) delay(wait)
            val (code, body) = try {
                withContext(Dispatchers.IO) {
                    val conn = URL(url).openConnection() as HttpURLConnection
                    conn.setRequestProperty("User-Agent", USER_AGENT)
                    conn.setRequestProperty("Accept", "application/json")
                    conn.connectTimeout = 15000
                    conn.readTimeout = 20000
                    try {
                        val c = conn.responseCode
                        c to (if (c == 200) conn.inputStream.use { ImageData.readLimited(it, MAX_JSON) }?.toString(Charsets.UTF_8) else null)
                    } finally {
                        conn.disconnect()
                    }
                }
            } finally {
                last = System.currentTimeMillis()
            }
            if (body != null) return@withLock JSONObject(body)
            if (code == 200) throw TextException(R.string.response_too_large, "MusicBrainz")
            if (code != 503 || attempt >= 2) throw TextException(R.string.http_status, "MusicBrainz", code)
            attempt++
        }
        @Suppress("UNREACHABLE_CODE")
        error("unreachable")
    }

    private fun enc(s: String) = URLEncoder.encode(s, "UTF-8")
    private fun quote(s: String) = "\"" + s.replace("\\", "\\\\").replace("\"", "\\\"") + "\""

    suspend fun searchReleases(artist: String, album: String): List<MbRelease> {
        val q = buildList {
            if (artist.isNotBlank()) add("artist:${quote(artist)}")
            if (album.isNotBlank()) add("release:${quote(album)}")
        }.joinToString(" AND ")
        if (q.isBlank()) return emptyList()
        val json = get("$BASE/release/?query=${enc(q)}&limit=25&fmt=json")
        val arr = json.optJSONArray("releases") ?: return emptyList()
        return (0 until arr.length()).map { parseRelease(arr.getJSONObject(it)) }
    }

    /**
     * Sucht einzelne Lieder (Aufnahmen). Jede Release, auf der die Aufnahme vorkommt, wird ein eigener
     * Treffer mit CD- und Titelnummer, damit man die richtige Ausgabe wählen kann.
     */
    suspend fun searchRecordings(title: String, artist: String, album: String = ""): List<RecordingMatch> {
        val q = buildList {
            if (title.isNotBlank()) add("recording:${quote(title)}")
            if (artist.isNotBlank()) add("artist:${quote(artist)}")
            if (album.isNotBlank()) add("release:${quote(album)}")
        }.joinToString(" AND ")
        if (title.isBlank()) return emptyList()
        return parseRecordings(get("$BASE/recording/?query=${enc(q)}&limit=25&fmt=json"))
    }

    internal fun parseRecordings(json: JSONObject): List<RecordingMatch> {
        val out = ArrayList<RecordingMatch>()
        json.optJSONArray("recordings").forEachObject { rec ->
            val recArtist = credit(rec)
            val score = rec.optDouble("score", 0.0) / 100
            rec.optJSONArray("releases").forEachObject { rel ->
                val media = rel.optJSONArray("media")
                media.forEachObject { m ->
                    // Die Suche liefert je Medium nur die passende Spur; "track-offset" ist 0-basiert.
                    val tr = m.optJSONArray("track")?.optJSONObject(0)
                    val position = tr?.optString("number")?.toIntOrNull() ?: (m.optInt("track-offset", -1) + 1)
                    if (position <= 0) return@forEachObject
                    out += RecordingMatch(
                        recordingId = rec.optString("id"),
                        title = tr?.optString("title")?.ifBlank { null } ?: rec.optString("title"),
                        artist = recArtist,
                        lengthMs = tr?.optLong("length")?.takeIf { it > 0 } ?: rec.optLong("length"),
                        releaseId = rel.optString("id"),
                        releaseTitle = rel.optString("title"),
                        releaseArtist = credit(rel).ifBlank { recArtist },
                        date = rel.optString("date"),
                        country = rel.optString("country"),
                        disc = m.optInt("position", 1),
                        discCount = media?.length() ?: 1,
                        position = position,
                        trackCount = m.optInt("track-count", rel.optInt("track-count")),
                        score = score,
                    )
                }
            }
        }
        return out
    }

    suspend fun release(id: String): MbReleaseDetail {
        val json = get("$BASE/release/${enc(id)}?inc=recordings+artist-credits+labels&fmt=json")
        val media = json.optJSONArray("media")
        val tracks = ArrayList<MbTrack>()
        val discs = media?.length() ?: 0
        for (d in 0 until discs) {
            val medium = media!!.getJSONObject(d)
            val discNo = medium.optInt("position", d + 1)
            val ts = medium.optJSONArray("tracks") ?: continue
            for (t in 0 until ts.length()) {
                val tr = ts.getJSONObject(t)
                tracks += MbTrack(
                    disc = discNo,
                    position = tr.optString("number").toIntOrNull() ?: tr.optInt("position", t + 1),
                    title = tr.optString("title"),
                    artist = credit(tr).ifBlank { credit(json) },
                    lengthMs = tr.optLong("length"),
                    recordingId = tr.optJSONObject("recording")?.optString("id").orEmpty(),
                )
            }
        }
        return MbReleaseDetail(parseRelease(json), tracks, discs)
    }

    /** Cover der Release aus dem Cover Art Archive, 500 px. */
    suspend fun cover(releaseId: String): ByteArray? = withContext(Dispatchers.IO) {
        runCatching {
            val conn = URL("https://coverartarchive.org/release/${enc(releaseId)}/front-500").openConnection() as HttpURLConnection
            conn.setRequestProperty("User-Agent", USER_AGENT)
            conn.instanceFollowRedirects = true
            conn.connectTimeout = 15000
            conn.readTimeout = 30000
            try {
                if (conn.responseCode != 200) null
                // Nur ein echtes JPEG/PNG in vernünftiger Größe übernehmen.
                else conn.inputStream.use { ImageData.readLimited(it) }?.takeIf { ImageData.bounds(it) != null && ImageData.mimeType(it) != null }
            } finally {
                conn.disconnect()
            }
        }.getOrNull()
    }

    private fun credit(o: JSONObject): String {
        val arr = o.optJSONArray("artist-credit") ?: return ""
        return (0 until arr.length()).joinToString("") {
            val c = arr.getJSONObject(it)
            c.optString("name").ifBlank { c.optJSONObject("artist")?.optString("name").orEmpty() } + c.optString("joinphrase")
        }
    }

    private fun parseRelease(o: JSONObject): MbRelease {
        val media = o.optJSONArray("media")
        val format = media?.let { m -> (0 until m.length()).mapNotNull { m.getJSONObject(it).optString("format").takeIf(String::isNotBlank) }.distinct().joinToString(", ") }.orEmpty()
        val labels = o.optJSONArray("label-info")?.let { l -> (0 until l.length()).mapNotNull { l.getJSONObject(it).optJSONObject("label")?.optString("name") }.distinct().joinToString(", ") }.orEmpty()
        return MbRelease(
            id = o.optString("id"),
            title = o.optString("title"),
            artist = credit(o),
            date = o.optString("date"),
            country = o.optString("country"),
            format = format,
            trackCount = o.optInt("track-count", media?.let { m -> (0 until m.length()).sumOf { m.getJSONObject(it).optInt("track-count") } } ?: 0),
            label = labels,
        )
    }
}
