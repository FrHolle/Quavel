package strawberrytag.android.data

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.PorterDuff
import android.graphics.PorterDuffXfermode
import android.graphics.Rect
import android.graphics.drawable.AnimatedImageDrawable
import android.graphics.drawable.Drawable
import android.os.SystemClock
import com.awxkee.jxlcoder.JxlAnimatedImage
import com.awxkee.jxlcoder.PreferredColorConfig
import com.awxkee.jxlcoder.ScaleMode
import org.aomedia.avif.android.AvifDecoder
import java.io.ByteArrayOutputStream
import java.io.Closeable
import java.lang.ref.Reference
import java.nio.ByteBuffer

/** Liefert die Einzelbilder einer Animation nacheinander, nie von mehreren Threads zugleich. */
interface FrameSource : Closeable {
    /** [bitmap] bleibt gültig, bis zwei weitere Bilder geholt sind; [nextAt] nach [SystemClock.uptimeMillis]. */
    class Frame(val bitmap: Bitmap, val nextAt: Long)

    /** Ob das letzte Bild schon geliefert ist. */
    val finished: Boolean

    fun next(): Frame
    override fun close() = Unit
}

/** Bitmaps im Wechsel, damit nie in das gerade gezeigte Bild gezeichnet wird. */
private class Buffers(private val width: Int, private val height: Int) {
    private val bitmaps = arrayOfNulls<Bitmap>(3)
    private var index = 0

    fun next(): Bitmap {
        val bitmap = bitmaps[index] ?: Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888).also { bitmaps[index] = it }
        index = (index + 1) % bitmaps.size
        bitmap.eraseColor(Color.TRANSPARENT)
        return bitmap
    }
}

/**
 * GIF und WebP über das System. Gezeichnet wird auf eigene Bitmaps: Zeichnet das System die Animation selbst,
 * beginnt sie nach jeder Pause von vorn.
 */
class SystemFrames(private val drawable: AnimatedImageDrawable) : FrameSource {
    private val buffers = Buffers(drawable.intrinsicWidth, drawable.intrinsicHeight)
    private var started = false
    private var nextAt = 0L

    /** Nennt beim Zeichnen den Zeitpunkt des nächsten Bildes; das Drawable hält ihn nur schwach, daher das Feld. */
    private val callback = object : Drawable.Callback {
        override fun invalidateDrawable(who: Drawable) = Unit
        override fun scheduleDrawable(who: Drawable, what: Runnable, `when`: Long) { nextAt = `when` }
        override fun unscheduleDrawable(who: Drawable, what: Runnable) = Unit
    }

    override val finished: Boolean get() = started && !drawable.isRunning

    override fun next(): FrameSource.Frame {
        if (!started) {
            started = true
            drawable.callback = callback
            drawable.setBounds(0, 0, drawable.intrinsicWidth, drawable.intrinsicHeight)
            drawable.start()
        }
        val bitmap = buffers.next()
        nextAt = 0
        drawable.draw(Canvas(bitmap))
        return FrameSource.Frame(bitmap, nextAt)
    }
}

/** Setzt die Einzelbilder eines animierten PNG zusammen. */
class ApngFrames(private val apng: Apng, width: Int, height: Int) : FrameSource {
    private val order = FrameOrder(apng.frames.size, apng.plays)
    private val clock = FrameClock()
    private val buffers = Buffers(width, height)
    private val target = Rect(0, 0, width, height)
    private val image = Bitmap.createBitmap(apng.width, apng.height, Bitmap.Config.ARGB_8888)
    private val canvas = Canvas(image)
    private val replace = Paint().apply { xfermode = PorterDuffXfermode(PorterDuff.Mode.SRC) }
    private val clear = Paint().apply { xfermode = PorterDuffXfermode(PorterDuff.Mode.CLEAR) }
    private val smooth = Paint(Paint.FILTER_BITMAP_FLAG)

    override val finished: Boolean get() = order.finished

    override fun next(): FrameSource.Frame {
        val startedAt = SystemClock.uptimeMillis()
        val index = order.take()
        if (index == 0) image.eraseColor(Color.TRANSPARENT)
        val frame = apng.frames[index]
        val png = apng.png(frame)
        val part = checkNotNull(BitmapFactory.decodeByteArray(png, 0, png.size, BitmapFactory.Options().apply { inScaled = false }))
        check(part.width == frame.width && part.height == frame.height)

        val x = frame.x.toFloat()
        val y = frame.y.toFloat()
        val area = Rect(frame.x, frame.y, frame.x + frame.width, frame.y + frame.height)
        // Vor dem ersten Bild gibt es nichts, was wiederhergestellt werden könnte.
        val previous = if (frame.dispose == Apng.Dispose.Previous && index > 0) Bitmap.createBitmap(image, frame.x, frame.y, frame.width, frame.height) else null
        canvas.drawBitmap(part, x, y, if (frame.blendOver) null else replace)
        part.recycle()

        val bitmap = buffers.next()
        Canvas(bitmap).drawBitmap(image, null, target, smooth)

        // Für das nächste Bild vorbereiten.
        if (previous != null) canvas.drawBitmap(previous, x, y, replace)
        else if (frame.dispose != Apng.Dispose.Keep) canvas.drawRect(area, clear)
        return FrameSource.Frame(bitmap, clock.next(startedAt, frame.delayMs))
    }
}

/** AVIF über libavif, auf allen Android-Versionen gleich. */
class AvifFrames private constructor(
    private val decoder: AvifDecoder,
    /** Der Decoder liest daraus, solange er offen ist, hält den Puffer aber nicht selbst fest. */
    private val data: ByteBuffer,
    width: Int, height: Int,
) : FrameSource {
    // Negative Werte heißen endlos oder unbekannt.
    private val order = FrameOrder(decoder.frameCount, if (decoder.repetitionCount < 0) 0 else decoder.repetitionCount + 1)
    private val clock = FrameClock()
    private val buffers = Buffers(width, height)

    override val finished: Boolean get() = order.finished

    override fun next(): FrameSource.Frame {
        val startedAt = SystemClock.uptimeMillis()
        val index = order.take()
        val bitmap = buffers.next()
        val result = if (index == 0) decoder.nthFrame(0, bitmap) else decoder.nextFrame(bitmap)
        check(result == 0) { "AVIF: $result" }
        check(SystemClock.uptimeMillis() - startedAt < MAX_FRAME_MS)
        val seconds = decoder.frameDurations.getOrElse(index) { 0.0 }
        return FrameSource.Frame(bitmap, clock.next(startedAt, FrameClock.limit((seconds * 1000).toLong())))
    }

    override fun close() {
        decoder.release()
        // Ohne diesen Zugriff entfernt R8 das Feld, und der Puffer wird mitten in der Wiedergabe freigegeben.
        Reference.reachabilityFence(data)
    }

    companion object {
        private const val MAX_FRAMES = 10_000
        private const val MAX_FRAME_MS = 5000L

        fun open(data: ByteArray, maxEdge: Int): AvifFrames? {
            val buffer = ByteBuffer.allocateDirect(data.size).put(data).apply { rewind() }
            val decoder = AvifDecoder.create(buffer, 2) ?: return null
            var source: AvifFrames? = null
            try {
                if (decoder.frameCount in 2..MAX_FRAMES && AnimatedImage.playable(decoder.width, decoder.height, data.size)) {
                    val (w, h) = AnimatedImage.targetSize(decoder.width, decoder.height, maxEdge)
                    source = AvifFrames(decoder, buffer, w, h)
                }
                return source
            } finally {
                if (source == null) decoder.release()
            }
        }
    }
}

/** JPEG XL über jxl-coder. Der dekodiert für jedes Bild auch die vorigen, deshalb bleiben die Bilder im Speicher, bei größeren Animationen gepackt. */
class JxlFrames private constructor(private val image: JxlAnimatedImage, private val width: Int, private val height: Int) : FrameSource {
    private val count = image.numberOfFrames
    private val order = FrameOrder(count, image.loopsCount.coerceAtLeast(0))
    private val clock = FrameClock()
    private val bitmaps = if (width.toLong() * height * 4 * count <= MAX_BITMAP_BYTES) arrayOfNulls<Bitmap>(count) else null
    private val packed = arrayOfNulls<ByteArray>(count)
    private var packedBytes = 0L

    override val finished: Boolean get() = order.finished

    override fun next(): FrameSource.Frame {
        val startedAt = SystemClock.uptimeMillis()
        val index = order.take()
        val bitmap = bitmaps?.get(index)
            ?: packed[index]?.let { BitmapFactory.decodeByteArray(it, 0, it.size) }
            ?: image.getFrame(index, width, height).also { keep(index, it) }
        check(SystemClock.uptimeMillis() - startedAt < MAX_FRAME_MS)
        return FrameSource.Frame(bitmap, clock.next(startedAt, FrameClock.limit(image.getFrameDuration(index).toLong())))
    }

    private fun keep(index: Int, bitmap: Bitmap) {
        if (bitmaps != null) {
            bitmaps[index] = bitmap
        } else if (packedBytes < MAX_PACKED_BYTES) {
            val out = ByteArrayOutputStream()
            if (!bitmap.compress(Bitmap.CompressFormat.WEBP_LOSSY, 90, out)) return
            packed[index] = out.toByteArray()
            packedBytes += out.size()
        }
    }

    override fun close() = image.close()

    companion object {
        private const val MAX_FRAMES = 2000
        private const val MAX_FRAME_MS = 5000L
        private const val MAX_BITMAP_BYTES = 64L * 1024 * 1024
        private const val MAX_PACKED_BYTES = 32L * 1024 * 1024

        fun open(data: ByteArray, maxEdge: Int): JxlFrames? {
            // Liest zunächst nur die Köpfe der Einzelbilder.
            val image = JxlAnimatedImage(data, PreferredColorConfig.RGBA_8888, ScaleMode.RESIZE)
            var source: JxlFrames? = null
            try {
                val width = image.getWidth()
                val height = image.getHeight()
                if (image.numberOfFrames in 2..MAX_FRAMES && AnimatedImage.playable(width, height, data.size)) {
                    val (w, h) = AnimatedImage.targetSize(width, height, maxEdge)
                    source = JxlFrames(image, w, h)
                }
                return source
            } finally {
                if (source == null) image.close()
            }
        }
    }
}
