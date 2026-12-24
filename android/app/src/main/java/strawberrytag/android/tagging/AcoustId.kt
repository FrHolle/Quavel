package strawberrytag.android.tagging

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import strawberrytag.android.BuildConfig
import strawberrytag.android.R
import strawberrytag.android.TextException
import strawberrytag.android.UiText
import strawberrytag.android.data.ImageData
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder
import androidx.annotation.StringRes

/** Ein Treffer: Aufnahme auf einer bestimmten Release mit CD- und Titelnummer. */
data class RecordingMatch(
    val recordingId: String,
    val title: String,
    val artist: String,
    val lengthMs: Long,
    val releaseId: String,
    val releaseTitle: String,
    val releaseArtist: String,
    val date: String,
    val country: String,
    val disc: Int,
    val discCount: Int,
    val position: Int,
    val trackCount: Int,
    /** Sicherheit 0..1 (AcoustID-Score), bei der Textsuche der MusicBrainz-Score / 100. */
    val score: Double,
)

/** AcoustID hat die Anfrage abgelehnt; das trifft alle weiteren Dateien genauso. */
class AcoustIdException(@StringRes id: Int, vararg args: Any) : TextException(id, *args)

/**
 * AcoustID wie am Desktop: Fingerabdruck + Länge gegen die Datenbank, Antwort mit den
 * MusicBrainz-Aufnahmen samt Releases und Titelpositionen. Braucht einen eigenen Anwendungsschlüssel
 * (kostenlos auf acoustid.org), so wie in den Desktop-Einstellungen. Höchstens 3 Anfragen pro Sekunde.
 */
object AcoustId {
    private const val URL_LOOKUP = "https://api.acoustid.org/v2/lookup"
    private val USER_AGENT = "QuavelAndroid/${BuildConfig.VERSION_NAME} ( https://github.com/FrHolle/Quavel )"
    private val mutex = Mutex()
    private var last = 0L

    suspend fun lookup(apiKey: String, fp: AudioFingerprint): List<RecordingMatch> = mutex.withLock {
        val wait = 400L - (System.currentTimeMillis() - last)
        if (wait > 0) delay(wait)
        val body = listOf(
            "format" to "json", "client" to apiKey, "duration" to fp.durationSecs.toString(),
            "meta" to "recordings releases tracks", "fingerprint" to fp.fingerprint,
        ).joinToString("&") { (k, v) -> k + "=" + URLEncoder.encode(v, "UTF-8") }
        val text = try {
            withContext(Dispatchers.IO) {
                val conn = URL(URL_LOOKUP).openConnection() as HttpURLConnection
                conn.instanceFollowRedirects = false
                conn.requestMethod = "POST"
                conn.doOutput = true
                conn.setRequestProperty("User-Agent", USER_AGENT)
                conn.setRequestProperty("Content-Type", "application/x-www-form-urlencoded")
                conn.connectTimeout = 15000
                conn.readTimeout = 20000
                try {
                    conn.outputStream.use { it.write(body.toByteArray()) }
                    val code = conn.responseCode
                    val stream = if (code == 200) conn.inputStream else conn.errorStream
                    stream?.use { ImageData.readLimited(it, 4 * 1024 * 1024) }?.toString(Charsets.UTF_8)
                        ?: throw AcoustIdException(R.string.http_status, "AcoustID", code)
                } finally {
                    conn.disconnect()
                }
            }
        } finally {
            last = System.currentTimeMillis()
        }
        parse(JSONObject(text))
    }

    internal fun parse(json: JSONObject): List<RecordingMatch> {
        if (json.optString("status") != "ok") {
            val msg = json.optJSONObject("error")?.optString("message").orEmpty()
            throw if (msg.contains("invalid API key", ignoreCase = true)) AcoustIdException(R.string.acoustid_invalid_key)
            else AcoustIdException(R.string.acoustid_error, if (msg.isBlank()) UiText.Res(R.string.error) else msg)
        }
        val out = ArrayList<RecordingMatch>()
        json.optJSONArray("results").forEachObject { result ->
            val score = result.optDouble("score", 0.0)
            result.optJSONArray("recordings").forEachObject { rec ->
                val recArtist = artists(rec)
                val lengthMs = (rec.optDouble("duration", 0.0) * 1000).toLong()
                rec.optJSONArray("releases").forEachObject { rel ->
                    val date = rel.optJSONObject("date")?.let { d ->
                        listOf(d.optInt("year"), d.optInt("month"), d.optInt("day")).takeWhile { it > 0 }
                            .mapIndexed { i, v -> if (i == 0) v.toString() else v.toString().padStart(2, '0') }.joinToString("-")
                    }.orEmpty()
                    val discCount = rel.optInt("medium_count", 1)
                    rel.optJSONArray("mediums").forEachObject { medium ->
                        medium.optJSONArray("tracks").forEachObject { tr ->
                            out += RecordingMatch(
                                recordingId = rec.optString("id"),
                                title = tr.optString("title").ifBlank { rec.optString("title") },
                                artist = artists(tr).ifBlank { recArtist },
                                lengthMs = lengthMs,
                                releaseId = rel.optString("id"),
                                releaseTitle = rel.optString("title"),
                                releaseArtist = artists(rel).ifBlank { recArtist },
                                date = date,
                                country = rel.optString("country"),
                                disc = medium.optInt("position", 1),
                                discCount = discCount,
                                position = tr.optInt("position"),
                                trackCount = medium.optInt("track_count", rel.optInt("track_count")),
                                score = score,
                            )
                        }
                    }
                }
            }
        }
        return out
    }

    private fun artists(o: JSONObject): String {
        val arr = o.optJSONArray("artists") ?: return ""
        return (0 until arr.length()).joinToString("") {
            val a = arr.getJSONObject(it)
            a.optString("name") + a.optString("joinphrase", if (it < arr.length() - 1) ", " else "")
        }
    }
}

internal inline fun JSONArray?.forEachObject(block: (JSONObject) -> Unit) {
    if (this == null) return
    for (i in 0 until length()) optJSONObject(i)?.let(block)
}
