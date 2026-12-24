package strawberrytag.android.lyrics

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import strawberrytag.android.BuildConfig
import strawberrytag.android.R
import strawberrytag.android.TextException
import strawberrytag.android.data.ImageData
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder
import kotlin.math.abs
import kotlin.math.roundToLong

/** Ein Treffer von LRCLIB. Synchronisierte und reine Lyrics können jeweils fehlen. */
data class LyricsMatch(
    val id: Long,
    val title: String,
    val artist: String,
    val album: String,
    val durationSec: Double,
    val instrumental: Boolean,
    val plain: String,
    val synced: String,
) {
    val hasLyrics: Boolean get() = synced.isNotBlank() || plain.isNotBlank()

    /** Was angezeigt und gespeichert wird: synchronisiert, wenn vorhanden, sonst rein. */
    val text: String get() = synced.ifBlank { plain }
}

/**
 * LRCLIB (https://lrclib.net) ohne Schlüssel, wie am Desktop (`src/lyrics/lrcliblyricsprovider.cpp`).
 * Gesendet werden nur Titel, Interpret, Album und Länge des Songs, keine Gerätedaten.
 */
object Lrclib {
    private const val BASE = "https://lrclib.net/api"
    private const val MAX_JSON = 1024 * 1024

    /** Erlaubte Abweichung der Länge in Sekunden, wie bei LRCLIB selbst (±2 s) mit etwas Spiel. */
    const val DURATION_TOLERANCE_SEC = 5.0

    private val USER_AGENT = "Quavel-Android/${BuildConfig.VERSION_NAME} ( https://github.com/FrHolle/Quavel )"

    private fun enc(s: String) = URLEncoder.encode(s, "UTF-8")

    /** GET; gibt null bei 404 zurück. Nur HTTPS, keine Weiterleitungen, Antwort höchstens [MAX_JSON]. */
    private suspend fun get(url: String): String? = withContext(Dispatchers.IO) {
        val u = URL(url)
        if (u.protocol != "https") throw TextException(R.string.https_only)
        val conn = u.openConnection() as HttpURLConnection
        conn.instanceFollowRedirects = false
        conn.setRequestProperty("User-Agent", USER_AGENT)
        conn.setRequestProperty("Accept", "application/json")
        conn.connectTimeout = 15000
        conn.readTimeout = 20000
        try {
            when (val code = conn.responseCode) {
                200 -> conn.inputStream.use { ImageData.readLimited(it, MAX_JSON) }?.toString(Charsets.UTF_8)
                    ?: throw TextException(R.string.response_too_large, "LRCLIB")
                404 -> null
                else -> throw TextException(R.string.http_status, "LRCLIB", code)
            }
        } finally {
            conn.disconnect()
        }
    }

    /**
     * Sucht Lyrics zu einem Song. Erst der genaue Abruf (`/api/get` mit Länge), dann die freie Suche;
     * aus der Suche wird der beste Treffer nach [best] gewählt. Liefert alle Kandidaten, den besten zuerst.
     */
    suspend fun search(artist: String, title: String, album: String, durationMs: Long): List<LyricsMatch> {
        if (title.isBlank()) return emptyList()
        val exact = if (artist.isNotBlank() && durationMs > 0) {
            val q = buildString {
                append("track_name=").append(enc(title))
                append("&artist_name=").append(enc(artist))
                if (album.isNotBlank()) append("&album_name=").append(enc(album))
                append("&duration=").append((durationMs / 1000.0).roundToLong())
            }
            get("$BASE/get?$q")?.let { parseGet(it) }?.takeIf { it.hasLyrics }
        } else null

        val q = buildString {
            append("track_name=").append(enc(title))
            if (artist.isNotBlank()) append("&artist_name=").append(enc(artist))
        }
        val found = get("$BASE/search?$q")?.let { parseSearch(it) }.orEmpty()
        val ranked = rank(found, durationMs)
        return if (exact != null) listOf(exact) + ranked.filter { it.id != exact.id } else ranked
    }

    fun parseGet(json: String): LyricsMatch? = runCatching { parse(JSONObject(json)) }.getOrNull()

    fun parseSearch(json: String): List<LyricsMatch> = runCatching {
        val arr = JSONArray(json)
        (0 until arr.length()).mapNotNull { i -> arr.optJSONObject(i)?.let { runCatching { parse(it) }.getOrNull() } }
    }.getOrDefault(emptyList())

    private fun JSONObject.str(key: String): String = if (isNull(key)) "" else optString(key)

    private fun parse(o: JSONObject): LyricsMatch {
        // Nur Objekte, die wirklich nach einem Treffer aussehen (wie am Desktop geprüft).
        require(o.has("plainLyrics") || o.has("syncedLyrics") || o.has("instrumental"))
        return LyricsMatch(
            id = o.optLong("id"),
            title = o.str("trackName"),
            artist = o.str("artistName"),
            album = o.str("albumName"),
            durationSec = o.optDouble("duration", 0.0).takeUnless { it.isNaN() } ?: 0.0,
            instrumental = o.optBoolean("instrumental"),
            plain = o.str("plainLyrics").trim(),
            synced = o.str("syncedLyrics").trim(),
        )
    }

    /**
     * Ordnet die Treffer: nur solche mit Text; ist die Länge bekannt, nur solche innerhalb von
     * ±[toleranceSec]. Synchronisierte zuerst, dann die geringste Abweichung der Länge.
     */
    fun rank(matches: List<LyricsMatch>, durationMs: Long, toleranceSec: Double = DURATION_TOLERANCE_SEC): List<LyricsMatch> {
        val withText = matches.filter { it.hasLyrics }
        if (durationMs <= 0) return withText.sortedBy { if (it.synced.isNotBlank()) 0 else 1 }
        val seconds = durationMs / 1000.0
        return withText
            .filter { it.durationSec <= 0 || abs(it.durationSec - seconds) <= toleranceSec }
            .sortedWith(
                compareBy<LyricsMatch> { if (it.synced.isNotBlank()) 0 else 1 }
                    .thenBy { if (it.durationSec <= 0) Double.MAX_VALUE else abs(it.durationSec - seconds) },
            )
    }

    fun best(matches: List<LyricsMatch>, durationMs: Long): LyricsMatch? = rank(matches, durationMs).firstOrNull()
}
