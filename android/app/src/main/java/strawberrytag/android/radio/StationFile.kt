package strawberrytag.android.radio

import java.nio.ByteBuffer
import java.nio.charset.CharacterCodingException

/** Sender-Adressen aus einer `.m3u`- oder `.pls`-Datei. */
object StationFile {
    class Entry(val address: StreamAddress, val name: String, val image: String = "", val hls: Boolean = address.isHls)

    private const val LOGO = "tvg-logo"
    private const val HLS = "quavel-hls"
    private val ATTRIBUTE = Regex("\\s([A-Za-z][A-Za-z0-9-]*)=\"([^\"]*)\"")

    /** Auch manche `.m3u` enthalten HLS; dann ist die Datei selbst das, was der Player braucht. */
    fun isHls(data: ByteArray): Boolean = "#EXT-X-" in String(data, Charsets.ISO_8859_1)

    /** Alle brauchbaren Adressen in ihrer Reihenfolge; Pfade zu Dateien und andere Schemata fallen weg. */
    fun read(data: ByteArray): List<Entry> {
        val text = decode(data).removePrefix("\uFEFF")
        return if (text.trimStart().startsWith("[playlist]", ignoreCase = true)) pls(text) else if (isHls(data)) emptyList() else m3u(text)
    }

    /**
     * Sender als M3U-Datei in UTF-8. Die Adressen stehen vollständig darin, auch Zugangsschlüssel eigener Adressen;
     * darauf weist die Oberfläche vor dem Export hin.
     */
    fun write(stations: List<RadioStation>): String = buildString {
        append("#EXTM3U\n")
        for (station in stations) {
            append("#EXTINF:-1")
            if (station.image.isNotEmpty()) append(" $LOGO=\"${station.image}\"")
            if (station.hls) append(" $HLS=\"1\"")
            append(',').append(RadioStation.cleanName(station.name)).append('\n').append(station.url).append('\n')
        }
    }

    private fun m3u(text: String): List<Entry> {
        val entries = ArrayList<Entry>()
        var name = ""
        var attributes = emptyMap<String, String>()
        for (raw in text.lineSequence()) {
            val line = raw.trim()
            if (line.startsWith("#EXTINF:", ignoreCase = true)) {
                attributes = ATTRIBUTE.findAll(line).associate { it.groupValues[1].lowercase() to it.groupValues[2] }
                // Auch in den Angaben können Kommas stehen, der Name folgt auf das erste danach.
                name = line.replace(ATTRIBUTE, "").substringAfter(',', "")
            } else if (line.isNotEmpty() && !line.startsWith('#')) {
                entry(line, name, attributes[LOGO].orEmpty(), attributes[HLS] == "1")?.let(entries::add)
                name = ""
                attributes = emptyMap()
            }
        }
        return entries
    }

    private fun pls(text: String): List<Entry> {
        val files = sortedMapOf<Int, String>()
        val titles = HashMap<Int, String>()
        for (line in text.lineSequence()) {
            val key = line.substringBefore('=', "").trim().lowercase()
            val value = line.substringAfter('=', "").trim()
            if (key.startsWith("file")) key.substring(4).toIntOrNull()?.let { files[it] = value }
            else if (key.startsWith("title")) key.substring(5).toIntOrNull()?.let { titles[it] = value }
        }
        return files.mapNotNull { (number, url) -> entry(url, titles[number].orEmpty()) }
    }

    private fun entry(url: String, name: String, image: String = "", hls: Boolean = false): Entry? {
        // Ohne Schema wäre es ein Dateipfad.
        if (!url.startsWith("http://", ignoreCase = true) && !url.startsWith("https://", ignoreCase = true)) return null
        val address = StreamAddress.parse(url) ?: return null
        val logo = image.takeIf { it.startsWith("http", ignoreCase = true) }?.let(StreamAddress::parse)?.url.orEmpty()
        return Entry(address, RadioStation.cleanName(name), logo, hls || address.isHls)
    }

    /** UTF-8, sonst Windows-1252 wie bei vielen alten Dateien. */
    private fun decode(data: ByteArray): String = try {
        Charsets.UTF_8.newDecoder().decode(ByteBuffer.wrap(data)).toString()
    } catch (_: CharacterCodingException) {
        String(data, charset("windows-1252"))
    }
}
