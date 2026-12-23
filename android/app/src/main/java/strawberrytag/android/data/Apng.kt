package strawberrytag.android.data

import java.io.ByteArrayOutputStream
import java.util.zip.CRC32

/**
 * Zerlegt ein animiertes PNG in seine Einzelbilder, wie `src/imageformats/apngimagehandler.cpp` am Desktop.
 * Android liest davon nur das Standbild. Jedes Einzelbild ist komprimiert wie ein PNG und wird deshalb als
 * eigenes PNG ausgegeben; zusammengesetzt werden sie in [ApngFrames].
 */
class Apng private constructor(
    private val data: ByteArray,
    val width: Int,
    val height: Int,
    /** Wie oft die Animation läuft, 0 heißt endlos. */
    val plays: Int,
    val frames: List<Frame>,
    private val header: ByteArray,
    private val colorChunks: ByteArray,
) {
    enum class Dispose { Keep, Background, Previous }

    class Frame(
        val x: Int, val y: Int, val width: Int, val height: Int,
        val delayMs: Int, val dispose: Dispose,
        /** Über das bisherige Bild legen, sonst den Bereich ersetzen. */
        val blendOver: Boolean,
    ) {
        /** Stellen der Bilddaten in der Datei, ohne Kopien. */
        internal val parts = ArrayList<IntRange>()
    }

    /** Das Einzelbild als eigenständiges PNG. */
    fun png(frame: Frame): ByteArray {
        val out = ByteArrayOutputStream()
        out.write(data, 0, SIGNATURE)
        val size = ByteArray(8)
        putInt(size, 0, frame.width)
        putInt(size, 4, frame.height)
        writeChunk(out, "IHDR", listOf(size, header.copyOfRange(8, header.size)))
        out.write(colorChunks)
        writeChunk(out, "IDAT", frame.parts.map { data.copyOfRange(it.first, it.last + 1) })
        writeChunk(out, "IEND", emptyList())
        return out.toByteArray()
    }

    companion object {
        private const val SIGNATURE = 8
        private const val OVERHEAD = 12
        private val COLOR_CHUNKS = setOf("PLTE", "tRNS", "gAMA", "cHRM", "sRGB", "iCCP", "sBIT")

        /** Null, wenn die Animation fehlt oder fehlerhaft ist; dann bleibt das Standbild. */
        fun parse(d: ByteArray): Apng? {
            var header: ByteArray? = null
            var width = 0
            var height = 0
            var plays = 0
            var animated = false
            var imageDataSeen = false
            val colors = ByteArrayOutputStream()
            val frames = ArrayList<Frame>()

            var pos = SIGNATURE
            while (d.size - pos >= OVERHEAD) {
                val size = int(d, pos)
                if (size < 0 || size > d.size - pos - OVERHEAD) return null
                val type = String(d, pos + 4, 4, Charsets.ISO_8859_1)
                val start = pos + 8
                if (type == "IHDR") {
                    if (size != 13 || header != null) return null
                    header = d.copyOfRange(start, start + size)
                    width = int(d, start)
                    height = int(d, start + 4)
                    if (width <= 0 || height <= 0) return null
                } else if (header == null) {
                    return null
                } else when (type) {
                    "acTL" -> {
                        if (size < 8) return null
                        plays = int(d, start + 4).coerceAtLeast(0)
                        animated = true
                    }
                    "fcTL" -> frames += frame(d, start, size, width, height) ?: return null
                    "IDAT" -> {
                        imageDataSeen = true
                        // Ohne fcTL davor ist es nur das Standbild für Programme, die keine Animation zeigen.
                        frames.lastOrNull()?.parts?.add(start until start + size)
                    }
                    "fdAT" -> {
                        // Vorn steht eine laufende Nummer.
                        if (size < 4 || frames.isEmpty()) return null
                        frames.last().parts.add(start + 4 until start + size)
                    }
                    "IEND" -> break
                    in COLOR_CHUNKS -> if (!imageDataSeen) colors.write(d, pos, size + OVERHEAD)
                }
                pos += size + OVERHEAD
            }
            if (!animated || header == null || frames.size < 2 || frames.any { f -> f.parts.all { it.isEmpty() } }) return null
            return Apng(d, width, height, plays, frames, header, colors.toByteArray())
        }

        private fun frame(d: ByteArray, at: Int, size: Int, width: Int, height: Int): Frame? {
            if (size != 26) return null
            val w = int(d, at + 4)
            val h = int(d, at + 8)
            val x = int(d, at + 12)
            val y = int(d, at + 16)
            if (w <= 0 || h <= 0 || x < 0 || y < 0 || x.toLong() + w > width || y.toLong() + h > height) return null
            // Ein Nenner von 0 bedeutet Hundertstelsekunden.
            val denominator = short(d, at + 22).let { if (it == 0) 100 else it }
            val dispose = Dispose.entries.getOrNull(d[at + 24].toInt()) ?: return null
            return Frame(x, y, w, h, FrameClock.limit(short(d, at + 20) * 1000L / denominator), dispose, d[at + 25].toInt() == 1)
        }

        private fun short(d: ByteArray, i: Int) = ((d[i].toInt() and 0xFF) shl 8) or (d[i + 1].toInt() and 0xFF)
        private fun int(d: ByteArray, i: Int) = (short(d, i) shl 16) or short(d, i + 2)

        private fun putInt(d: ByteArray, i: Int, v: Int) {
            for (n in 0..3) d[i + n] = (v ushr (24 - 8 * n)).toByte()
        }

        private fun writeChunk(out: ByteArrayOutputStream, type: String, parts: List<ByteArray>) {
            val number = ByteArray(4)
            putInt(number, 0, parts.sumOf { it.size })
            out.write(number)
            val crc = CRC32()
            for (part in listOf(type.toByteArray(Charsets.ISO_8859_1)) + parts) {
                crc.update(part)
                out.write(part)
            }
            putInt(number, 0, crc.value.toInt())
            out.write(number)
        }
    }
}
