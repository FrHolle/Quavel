package strawberrytag.android.data

import android.graphics.Bitmap
import com.awxkee.jxlcoder.JxlCoder
import com.awxkee.jxlcoder.PreferredColorConfig
import com.awxkee.jxlcoder.ScaleMode
import org.aomedia.avif.android.AvifDecoder
import java.nio.ByteBuffer
import java.util.concurrent.Semaphore

/** Standbilder in Formaten, die Android nicht liest: JPEG XL, und AVIF vor Android 12. */
object ExtraFormats {
    /** Vor dem Verkleinern wird das ganze Bild dekodiert. */
    private const val MAX_PIXELS = 4096L * 4096L

    /** Beim Blättern werden viele Cover zugleich geladen, große bräuchten zusammen zu viel Speicher. */
    private val atOnce = Semaphore(2)

    /** Pixelmaße, oder null, wenn es kein lesbares Bild dieser Formate ist. */
    fun size(data: ByteArray): Pair<Int, Int>? = guarded {
        when {
            AnimatedImage.isJxl(data) -> JxlCoder.getSize(data)?.let { it.width to it.height }
            AnimatedImage.isAvif(data) -> {
                val info = AvifDecoder.Info()
                if (AvifDecoder.getInfo(direct(data), data.size, info)) info.width to info.height else null
            }
            else -> null
        }
    }?.takeIf { (w, h) -> w > 0 && h > 0 && w.toLong() * h <= MAX_PIXELS }

    /** Erstes Bild, verkleinert auf höchstens [maxPx] Kantenlänge. */
    fun decode(data: ByteArray, maxPx: Int): Bitmap? {
        val (width, height) = size(data) ?: return null
        val (w, h) = AnimatedImage.targetSize(width, height, maxPx)
        return guarded {
            atOnce.acquire()
            try {
                decodeFull(data, w, h)
            } finally {
                atOnce.release()
            }
        }
    }

    private fun decodeFull(data: ByteArray, w: Int, h: Int): Bitmap? {
        if (AnimatedImage.isJxl(data)) return JxlCoder.decodeSampled(data, w, h, PreferredColorConfig.RGBA_8888, ScaleMode.RESIZE)
        val bitmap = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
        return bitmap.takeIf { AvifDecoder.decode(direct(data), data.size, it) }
    }

    private fun direct(data: ByteArray): ByteBuffer = ByteBuffer.allocateDirect(data.size).put(data).apply { rewind() }

    /** Auch eine nicht ladbare native Bibliothek oder fehlender Speicher heißt nur: kein Bild. */
    private inline fun <T> guarded(block: () -> T?): T? = try { block() } catch (_: Throwable) { null }
}
