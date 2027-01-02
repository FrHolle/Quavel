package strawberrytag.android.radio

import java.io.FilterInputStream
import java.io.IOException
import java.io.InputStream
import java.net.HttpURLConnection
import java.net.SocketTimeoutException
import java.net.URL
import javax.net.ssl.SSLException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import strawberrytag.android.BuildConfig
import strawberrytag.android.data.ImageData

/** Kleine Abrufe für Webradio, nur https und begrenzt in der Größe. */
object RadioHttp {
    /** So nennt sich die App auch beim Sender; Radio Browser bittet um einen sprechenden Namen. */
    val USER_AGENT = "Quavel-Android/${BuildConfig.VERSION_NAME}"
    private const val MAX_STATION_FILE = 256 * 1024
    private const val MAX_IMAGE = 2 * 1024 * 1024
    private const val MAX_JSON = 8 * 1024 * 1024
    /** Für den ganzen Abruf. Die Wartezeit der Verbindung gilt nur je Lesevorgang. */
    private const val MAX_READ_MS = 30_000L

    suspend fun json(url: String): String = withContext(Dispatchers.IO) {
        connect(url) { conn -> read(conn, MAX_JSON).toString(Charsets.UTF_8) }
    }

    suspend fun image(url: String): ByteArray = withContext(Dispatchers.IO) { connect(url) { conn -> read(conn, MAX_IMAGE) } }

    /** Inhalt einer Senderdatei oder null, wenn unter der Adresse schon der Ton selbst kommt. */
    suspend fun stationFile(url: String): ByteArray? = withContext(Dispatchers.IO) {
        connect(url) { conn -> if (isAudio(conn.contentType)) null else read(conn, MAX_STATION_FILE) }
    }

    /** `audio/x-mpegurl` und `audio/x-scpls` sind trotz ihres Namens Listen. */
    internal fun isAudio(contentType: String?): Boolean {
        val type = contentType.orEmpty().substringBefore(';').trim().lowercase()
        return (type.startsWith("audio/") || type == "application/ogg") && "mpegurl" !in type && "scpls" !in type
    }

    private fun read(conn: HttpURLConnection, max: Int): ByteArray =
        conn.inputStream.use { ImageData.readLimited(TimeLimited(it, MAX_READ_MS), max) } ?: throw RadioException(RadioException.Reason.TOO_LARGE)

    /** Bricht ab, wenn die Daten zu lange tröpfeln. */
    internal class TimeLimited(input: InputStream, private val maxMs: Long, private val now: () -> Long = { System.nanoTime() / 1_000_000 }) : FilterInputStream(input) {
        private val startedAt = now()

        private fun check() {
            if (now() - startedAt > maxMs) throw SocketTimeoutException()
        }

        override fun read(): Int = super.read().also { check() }
        override fun read(b: ByteArray, off: Int, len: Int): Int = super.read(b, off, len).also { check() }
    }

    private fun <T> connect(url: String, use: (HttpURLConnection) -> T): T {
        val address = URL(url)
        if (address.protocol != "https") throw RadioException(RadioException.Reason.NO_HTTPS)
        val conn = address.openConnection() as HttpURLConnection
        // Weiterleitungen folgt Android nur innerhalb von https; der Wechsel zu http kommt hier als 3xx an.
        conn.setRequestProperty("User-Agent", USER_AGENT)
        conn.useCaches = false
        conn.connectTimeout = 10000
        conn.readTimeout = 15000
        try {
            when (conn.responseCode) {
                200 -> return use(conn)
                in 300..399 -> throw RadioException(RadioException.Reason.NO_HTTPS)
                404, 410 -> throw RadioException(RadioException.Reason.NOT_FOUND)
                else -> throw RadioException(RadioException.Reason.UNREACHABLE)
            }
        } catch (e: RadioException) {
            throw e
        } catch (_: SSLException) {
            throw RadioException(RadioException.Reason.NO_HTTPS)
        } catch (_: IOException) {
            // Die Meldung des Systems kann die Adresse enthalten und wird deshalb nicht weitergegeben.
            throw RadioException(RadioException.Reason.UNREACHABLE)
        } finally {
            conn.disconnect()
        }
    }
}
