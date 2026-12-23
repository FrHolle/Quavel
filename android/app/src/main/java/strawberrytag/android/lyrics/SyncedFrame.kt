package strawberrytag.android.lyrics

import java.util.Locale

/** Synchronisierter Songtext aus dem ID3-Feld SYLT, in das ihn der Desktop bei MP3 schreibt. */
object SyncedFrame {
    /**
     * [data] sind die Einträge des Feldes: Text, Nullzeichen und 4 Byte Zeit in Millisekunden.
     * [encoding] ist die Kennung nach ID3v2 (0 Latin-1, 1 UTF-16 mit Kennung, 2 UTF-16BE, 3 UTF-8).
     * Ergebnis ist LRC, leer bei beschädigten Daten.
     */
    fun toLrc(data: ByteArray, encoding: Int): String {
        val wide = encoding == 1 || encoding == 2
        val step = if (wide) 2 else 1
        val lines = ArrayList<String>()
        var pos = 0
        var utf16 = Charsets.UTF_16BE
        while (pos < data.size) {
            var end = pos
            while (end + step <= data.size && !(data[end] == 0.toByte() && (!wide || data[end + 1] == 0.toByte()))) end += step
            val timeAt = end + step
            if (timeAt + 4 > data.size) return ""
            if (wide && end - pos >= 2) {
                val bom = (data[pos].toInt() and 0xFF shl 8) or (data[pos + 1].toInt() and 0xFF)
                // Die Kennung kann nur beim ersten Eintrag stehen.
                if (bom == 0xFFFE) utf16 = Charsets.UTF_16LE else if (bom == 0xFEFF) utf16 = Charsets.UTF_16BE
            }
            val charset = if (wide) utf16 else if (encoding == 3) Charsets.UTF_8 else Charsets.ISO_8859_1
            val text = String(data, pos, end - pos, charset).filter { it != '\uFEFF' && it != '\n' && it != '\r' }.trim()
            var ms = 0L
            for (k in 0 until 4) ms = (ms shl 8) or (data[timeAt + k].toLong() and 0xFF)
            lines += String.format(Locale.ROOT, "[%02d:%02d.%03d]%s", ms / 60_000, ms / 1000 % 60, ms % 1000, text)
            pos = timeAt + 4
        }
        return lines.joinToString("\n")
    }
}
