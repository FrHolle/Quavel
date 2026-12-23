package strawberrytag.android.data

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.ImageDecoder
import android.graphics.drawable.AnimatedImageDrawable
import android.graphics.drawable.Drawable
import android.media.MediaMetadataRetriever
import android.net.Uri
import android.os.SystemClock
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import java.nio.ByteBuffer

/**
 * Ein laufendes animiertes Cover. Gezeichnet wird Bild für Bild auf eigene Bitmaps, außerhalb des Hauptthreads:
 * Zeichnet das System die Animation selbst, beginnt sie nach jeder Pause von vorn. So bleibt sie stehen und läuft
 * an derselben Stelle weiter, wie am Desktop.
 */
class CoverAnimation private constructor(private val drawable: AnimatedImageDrawable) {
    private val mutex = Mutex()
    private var started = false
    private var finished = false
    private var nextAt = 0L
    private var next = 0

    // Mehrere Bitmaps im Wechsel, damit nie in das gerade gezeigte Bild gezeichnet wird.
    private val buffers = arrayOfNulls<Bitmap>(3)

    /** Nennt beim Zeichnen den Zeitpunkt des nächsten Bildes; das Drawable hält ihn nur schwach, daher das Feld. */
    private val callback = object : Drawable.Callback {
        override fun invalidateDrawable(who: Drawable) = Unit
        override fun scheduleDrawable(who: Drawable, what: Runnable, `when`: Long) { nextAt = `when` }
        override fun unscheduleDrawable(who: Drawable, what: Runnable) = Unit
    }

    /** Spielt ab, bis die Coroutine abgebrochen wird (Pause) oder die Animation endet. */
    suspend fun play(onFrame: (Bitmap) -> Unit) = mutex.withLock {
        withContext(Dispatchers.Default) {
            while (!finished) {
                // Bei Fehlern bleibt das zuletzt gezeigte Bild stehen.
                val frame = try {
                    drawFrame()
                } catch (e: Exception) {
                    finished = true
                    break
                } catch (e: OutOfMemoryError) {
                    finished = true
                    break
                }
                onFrame(frame)
                if (!drawable.isRunning) finished = true
                else delay((nextAt - SystemClock.uptimeMillis()).coerceAtLeast(MIN_DELAY_MS))
            }
        }
    }

    private fun drawFrame(): Bitmap {
        if (!started) {
            started = true
            drawable.callback = callback
            drawable.start()
        }
        val w = drawable.intrinsicWidth
        val h = drawable.intrinsicHeight
        val bitmap = buffers[next] ?: Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888).also { buffers[next] = it }
        next = (next + 1) % buffers.size
        bitmap.eraseColor(0)
        drawable.setBounds(0, 0, w, h)
        nextAt = 0
        drawable.draw(Canvas(bitmap))
        return bitmap
    }

    companion object {
        /** Höchstens gut 60 Bilder je Sekunde. */
        private const val MIN_DELAY_MS = 16L

        private class NotPlayable : RuntimeException()

        /**
         * Lädt die Animation aus [data] oder, wenn der Player keine Bilddaten liefert, aus der lokalen Datei [uri].
         * Null bei Standbildern, zu großen oder kaputten Bildern und Formaten, die das System nicht animiert.
         */
        suspend fun load(context: Context, uri: Uri?, data: ByteArray?, maxEdge: Int): CoverAnimation? = withContext(Dispatchers.IO) {
            try {
                (data ?: uri?.let { embeddedPicture(context, it) })?.let { decode(it, maxEdge) }
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                null
            } catch (e: OutOfMemoryError) {
                null
            }
        }

        /** media3 liest aus M4A nur JPEG und PNG; GIF kommt deshalb über das System. */
        private fun embeddedPicture(context: Context, uri: Uri): ByteArray? {
            if (uri.scheme != "content" && uri.scheme != "file") return null
            return MediaMetadataRetriever().use {
                it.setDataSource(context, uri)
                it.embeddedPicture
            }
        }

        private fun decode(data: ByteArray, maxEdge: Int): CoverAnimation? {
            if (data.size > ImageData.MAX_BYTES || AnimatedImage.detect(data) == null) return null
            val drawable = ImageDecoder.decodeDrawable(ImageDecoder.createSource(ByteBuffer.wrap(data))) { decoder, info, _ ->
                val size = info.size
                // Abbrechen, bevor das Bild dekodiert wird.
                if (!info.isAnimated || !AnimatedImage.playable(size.width, size.height, data.size)) throw NotPlayable()
                val (w, h) = AnimatedImage.targetSize(size.width, size.height, maxEdge)
                decoder.setTargetSize(w, h)
            }
            return (drawable as? AnimatedImageDrawable)?.let(::CoverAnimation)
        }
    }
}
