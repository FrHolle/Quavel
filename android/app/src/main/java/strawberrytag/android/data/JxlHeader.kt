package strawberrytag.android.data

/**
 * Liest aus dem Kopf eines JPEG-XL-Bildes nur, ob es animiert ist (ISO/IEC 18181-1, SizeHeader und ImageMetadata).
 */
internal object JxlHeader {
    private val container = byteArrayOf(0, 0, 0, 0x0C, 0x4A, 0x58, 0x4C, 0x20, 0x0D, 0x0A, 0x87.toByte(), 0x0A)

    /** Mehr als der Kopf bis zur Angabe zur Animation je braucht. */
    private const val HEADER_BYTES = 64

    fun isJxl(d: ByteArray): Boolean = isCodestream(d, 0) || (d.size >= container.size && container.indices.all { d[it] == container[it] })

    fun isAnimated(d: ByteArray): Boolean = codestreamStart(d)?.let { runCatching { animated(Bits(it)) }.getOrNull() } ?: false

    private fun isCodestream(d: ByteArray, at: Int) = d.size >= at + 2 && d[at] == 0xFF.toByte() && d[at + 1] == 0x0A.toByte()

    /** Anfang des Datenstroms; im Container kann er auf mehrere `jxlp`-Teile verteilt sein. */
    private fun codestreamStart(d: ByteArray): ByteArray? {
        if (isCodestream(d, 0)) return d.copyOf(minOf(d.size, HEADER_BYTES))
        if (!isJxl(d)) return null
        var out = ByteArray(0)
        var pos = 0L
        while (pos + 8 <= d.size && out.size < HEADER_BYTES) {
            val p = pos.toInt()
            var size = number(d, p, 4)
            var start = p + 8
            if (size == 1L) {
                if (p + 16 > d.size) break
                size = number(d, p + 8, 8)
                start = p + 16
            }
            val end = if (size == 0L) d.size.toLong() else pos + size
            if (end < start) break
            val type = String(d, p + 4, 4, Charsets.ISO_8859_1)
            if (type == "jxlc" || type == "jxlp") {
                // jxlp beginnt mit einer laufenden Nummer.
                val from = if (type == "jxlp") start + 4 else start
                val to = minOf(end, d.size.toLong(), from.toLong() + HEADER_BYTES).toInt()
                if (from < to) out += d.copyOfRange(from, to)
            }
            pos = end
        }
        return out.takeIf { isCodestream(it, 0) }
    }

    private fun number(d: ByteArray, at: Int, bytes: Int): Long = (0 until bytes).fold(0L) { n, i -> (n shl 8) or (d[at + i].toLong() and 0xFF) }

    private fun animated(b: Bits): Boolean {
        b.skip(16)
        size(b)
        if (b.flag()) return false // all_default
        if (!b.flag()) return false // extra_fields
        b.skip(3) // orientation
        if (b.flag()) size(b) // intrinsic_size
        if (b.flag()) preview(b)
        return b.flag() // have_animation
    }

    private fun size(b: Bits) {
        val small = b.flag()
        fun edge() = if (small) b.skip(5) else b.skip(intArrayOf(9, 13, 18, 30)[b.read(2)])
        edge()
        if (b.read(3) == 0) edge()
    }

    private fun preview(b: Bits) {
        val div8 = b.flag()
        val widths = if (div8) intArrayOf(0, 0, 5, 9) else intArrayOf(6, 8, 10, 12)
        b.skip(widths[b.read(2)])
        if (b.read(3) == 0) b.skip(widths[b.read(2)])
    }

    /** Bits ab dem niederwertigsten; hinter dem Ende gibt es einen Fehler. */
    private class Bits(private val d: ByteArray) {
        private var pos = 0
        fun flag() = read(1) == 1
        fun skip(n: Int) { pos += n }
        fun read(n: Int): Int = (0 until n).fold(0) { v, i -> v or (((d[pos ushr 3].toInt() ushr (pos++ and 7)) and 1) shl i) }
    }
}
