package strawberrytag.android.data

/**
 * Erkennt animierte Cover am Inhalt, ohne sie zu dekodieren. Kaputte oder abgeschnittene Daten gelten als Standbild.
 * Abgespielt werden sie von [CoverAnimation].
 */
object AnimatedImage {
    enum class Format(val mime: String) {
        Gif("image/gif"),
        /** APNG, eine PNG-Datei; Programme ohne Unterstützung zeigen das Standbild. */
        Png("image/png"),
        WebP("image/webp"),
        Avif("image/avif"),
        Jxl("image/jxl"),
    }

    /** Größere Animationen laufen nicht, wie am Desktop; jedes Einzelbild wird während der Wiedergabe dekodiert. */
    const val MAX_PIXELS = 2048L * 2048L

    /** Format der Animation, oder null bei Standbildern und unbekannten Daten. */
    fun detect(data: ByteArray): Format? = when {
        data.hasText(0, "GIF87a") || data.hasText(0, "GIF89a") -> Format.Gif.takeIf { gifAnimated(data) }
        data.size >= 8 && data.u32(0) == 0x89504E47L && data.u32(4) == 0x0D0A1A0AL -> Format.Png.takeIf { pngAnimated(data) }
        data.hasText(0, "RIFF") && data.hasText(8, "WEBP") -> Format.WebP.takeIf { webpAnimated(data) }
        data.hasText(4, "ftyp") -> Format.Avif.takeIf { hasBrand(data, "avis") }
        isJxl(data) -> Format.Jxl.takeIf { JxlHeader.isAnimated(data) }
        else -> null
    }

    /** JPEG XL, animiert oder nicht: nackter Datenstrom oder Container. */
    fun isJxl(data: ByteArray): Boolean = JxlHeader.isJxl(data)

    /** AVIF, animiert oder nicht. */
    fun isAvif(data: ByteArray): Boolean = data.hasText(4, "ftyp") && (hasBrand(data, "avif") || hasBrand(data, "avis"))

    /** M4A kennt als animiertes Cover nur GIF und PNG. */
    fun lostInM4a(data: ByteArray): Boolean = when (detect(data)) {
        Format.WebP, Format.Avif, Format.Jxl -> true
        Format.Gif, Format.Png, null -> false
    }

    /** Ob eine Animation mit diesen Maßen abgespielt wird. */
    fun playable(width: Int, height: Int, bytes: Int): Boolean =
        width > 0 && height > 0 && width.toLong() * height <= MAX_PIXELS && bytes <= ImageData.MAX_BYTES

    /** Verkleinert auf höchstens [maxEdge] Kantenlänge, vergrößert nie. */
    fun targetSize(width: Int, height: Int, maxEdge: Int): Pair<Int, Int> {
        val edge = maxOf(width, height)
        if (edge <= maxEdge) return width to height
        return (width.toLong() * maxEdge / edge).toInt().coerceAtLeast(1) to (height.toLong() * maxEdge / edge).toInt().coerceAtLeast(1)
    }

    /** Mindestens zwei Einzelbilder. */
    private fun gifAnimated(d: ByteArray): Boolean {
        if (d.size < 13) return false
        var pos = 13 + colorTable(d.u8(10))
        var frames = 0
        while (pos < d.size) {
            when (d.u8(pos)) {
                0x2C -> {
                    if (++frames == 2) return true
                    if (pos + 10 > d.size) return false
                    // Bildbeschreibung, Farbtabelle und ein Byte LZW-Codegröße.
                    pos = skipBlocks(d, pos + 10 + colorTable(d.u8(pos + 9)) + 1)
                }
                0x21 -> pos = skipBlocks(d, pos + 2)
                else -> return false
            }
        }
        return false
    }

    private fun colorTable(flags: Int) = if (flags and 0x80 != 0) 3 shl ((flags and 7) + 1) else 0

    private fun skipBlocks(d: ByteArray, start: Int): Int {
        var pos = start
        while (pos < d.size) {
            val n = d.u8(pos)
            pos += n + 1
            if (n == 0) break
        }
        return pos
    }

    /** `acTL` mit mehr als einem Bild muss vor den Bilddaten stehen. */
    private fun pngAnimated(d: ByteArray): Boolean {
        var pos = 8L
        while (pos + 12 <= d.size) {
            val p = pos.toInt()
            if (d.hasText(p + 4, "acTL")) return d.u32(p + 8) > 1
            if (d.hasText(p + 4, "IDAT") || d.hasText(p + 4, "IEND")) return false
            pos += 12 + d.u32(p)
        }
        return false
    }

    /** Animations-Flag im Kopf und mindestens zwei Einzelbilder. */
    private fun webpAnimated(d: ByteArray): Boolean {
        if (d.size < 21 || !d.hasText(12, "VP8X") || d.u8(20) and 0x02 == 0) return false
        var pos = 12L
        var frames = 0
        while (pos + 8 <= d.size) {
            val p = pos.toInt()
            if (d.hasText(p, "ANMF") && ++frames == 2) return true
            val size = d.u32le(p + 4)
            pos += 8 + size + (size and 1)
        }
        return false
    }

    /** Haupt- oder verträgliche Marke; `avis` steht für eine Bildfolge. */
    private fun hasBrand(d: ByteArray, brand: String): Boolean {
        val end = minOf(d.u32(0), d.size.toLong(), 256L).toInt()
        // An Stelle 12 steht die Versionsnummer, keine Marke.
        return (8..end - 4 step 4).any { it != 12 && d.hasText(it, brand) }
    }

    private fun ByteArray.u8(i: Int) = this[i].toInt() and 0xFF
    private fun ByteArray.u32(i: Int) = (u8(i).toLong() shl 24) or (u8(i + 1).toLong() shl 16) or (u8(i + 2).toLong() shl 8) or u8(i + 3).toLong()
    private fun ByteArray.u32le(i: Int) = (u8(i + 3).toLong() shl 24) or (u8(i + 2).toLong() shl 16) or (u8(i + 1).toLong() shl 8) or u8(i).toLong()
    private fun ByteArray.hasText(at: Int, text: String) = at + text.length <= size && text.indices.all { this[at + it].toInt() == text[it].code }
}
