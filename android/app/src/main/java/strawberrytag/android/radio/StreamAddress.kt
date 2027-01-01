package strawberrytag.android.radio

import java.net.IDN
import java.net.URL

/** Adresse eines Senders, immer https. */
class StreamAddress private constructor(
    val url: String,
    /** War als http angegeben; ob der Sender auch https kann, zeigt erst die Verbindung. */
    val upgraded: Boolean,
) {
    private val path: String get() = url.substringAfter("://").substringAfter('/', "").substringBefore('?').lowercase()

    /** Datei mit Sender-Adressen, die erst gelesen werden muss. `.m3u8` ist meist HLS und geht direkt an den Player. */
    val isStationFile: Boolean get() = path.endsWith(".m3u") || path.endsWith(".pls")

    val isHls: Boolean get() = path.endsWith(".m3u8")

    val host: String get() = hostOf(url)

    /** Zeigt ohne Namensauflösung erkennbar auf dieses Gerät oder ins eigene Netz. */
    val isLocal: Boolean get() = isLocalHost(host)

    override fun toString() = "StreamAddress"

    companion object {
        private const val MAX_LENGTH = 4096
        private val SCHEME = Regex("^[A-Za-z][A-Za-z0-9+.-]*://")
        private val HOST = Regex("[a-z0-9_]([a-z0-9_.-]*[a-z0-9_])?\\.?")
        private val IPV6 = Regex("\\[[0-9a-f:.]+]")

        /**
         * Macht aus einer Eingabe eine https-Adresse; ohne Schema wird https angenommen. Der Port bleibt, nur 80 entfällt.
         * Null bei anderen Schemata, ohne Host, mit Benutzername im Host-Teil oder mit Steuerzeichen.
         */
        fun parse(input: String): StreamAddress? {
            val text = input.trim()
            if (text.isEmpty() || text.length > MAX_LENGTH || text.any { it.isISOControl() } || '\\' in text) return null
            val full = if (SCHEME.containsMatchIn(text)) text else "https://$text"
            val parsed = runCatching { URL(full) }.getOrNull() ?: return null
            val http = parsed.protocol.equals("http", ignoreCase = true)
            if (!http && !parsed.protocol.equals("https", ignoreCase = true)) return null
            if (!parsed.userInfo.isNullOrEmpty() || '@' in parsed.authority.orEmpty()) return null
            val host = host(parsed.host.orEmpty()) ?: return null
            if (parsed.port == 0 || parsed.port > 65535) return null
            val port = if (parsed.port == -1 || parsed.port == 443 || (http && parsed.port == 80)) "" else ":${parsed.port}"
            val file = encode(parsed.file.orEmpty()).let { if (it.startsWith('/')) it else "/$it" }
            return StreamAddress("https://$host$port$file", http)
        }

        fun hostOf(url: String): String = runCatching { URL(url).host }.getOrNull().orEmpty().lowercase().trimEnd('.')

        private val NUMBER = Regex("0x[0-9a-f]*|[0-9]+")

        internal fun isLocalHost(host: String): Boolean {
            if (host.startsWith('[')) {
                val address = host.removeSurrounding("[", "]")
                // Öffentliche IPv6-Adressen beginnen mit 2 oder 3.
                return !(address.substringBefore(':').length == 4 && address[0] in '2'..'3')
            }
            if ('.' !in host || LOCAL_ENDINGS.any { host.endsWith(it) }) return true
            val parts = host.split('.')
            if (!parts.all(NUMBER::matches)) return false
            // Verkürzte, oktale und hexadezimale Schreibweisen nennt kein öffentlicher Sender.
            val bytes = parts.map { part -> part.toIntOrNull()?.takeIf { it <= 255 && it.toString() == part } ?: return true }
            if (bytes.size != 4) return true
            val (a, b) = bytes
            return a == 0 || a == 10 || a == 127 || a >= 224 || (a == 100 && b in 64..127) || (a == 169 && b == 254) || (a == 172 && b in 16..31) || (a == 192 && b == 168)
        }

        private val LOCAL_ENDINGS = listOf(".local", ".localhost", ".lan", ".home", ".internal", ".home.arpa", ".fritz.box")

        private fun host(raw: String): String? {
            val lower = raw.lowercase()
            if (IPV6.matches(lower)) return lower
            val ascii = if (lower.all { it.code < 128 }) lower else runCatching { IDN.toASCII(lower).lowercase() }.getOrNull() ?: return null
            return ascii.takeIf { HOST.matches(it) && ".." !in it }
        }

        /** Leerzeichen und Umlaute umschreiben, vorhandene %-Folgen bleiben. */
        private fun encode(file: String): String = buildString {
            for (b in file.toByteArray(Charsets.UTF_8)) {
                val c = b.toInt() and 0xff
                if (c <= 0x20 || c >= 0x7f || c.toChar() in "\"<>^`{|}") append('%').append("%02X".format(c)) else append(c.toChar())
            }
        }
    }
}
