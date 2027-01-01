package strawberrytag.android.data

import android.content.Context
import android.graphics.Bitmap
import android.graphics.ImageDecoder
import android.graphics.drawable.AnimatedImageDrawable
import android.net.Uri
import android.os.SystemClock
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import java.nio.ByteBuffer

/**
 * Ein laufendes animiertes Cover. Dekodiert wird Bild für Bild außerhalb des Hauptthreads. Bei Pause bleibt es
 * stehen und läuft danach an derselben Stelle weiter, wie am Desktop.
 */
class CoverAnimation private constructor(private val source: FrameSource) {
    private val mutex = Mutex()
    private var failed = false

    /** In der Pause fertig gewordenes Bild, kommt beim Weiterspielen als erstes. */
    private var pending: FrameSource.Frame? = null

    /** Spielt ab, bis die Coroutine abgebrochen wird (Pause) oder die Animation endet. */
    suspend fun play(onFrame: (Bitmap) -> Unit) = mutex.withLock {
        withContext(Dispatchers.Default) {
            while (!failed && (pending != null || !source.finished)) {
                val frame = pending ?: try {
                    source.next()
                } catch (_: Throwable) {
                    // Auch fehlender Speicher: Das zuletzt gezeigte Bild bleibt stehen.
                    failed = true
                    break
                }
                pending = frame
                ensureActive()
                pending = null
                onFrame(frame.bitmap)
                if (!source.finished) delay((frame.nextAt - SystemClock.uptimeMillis()).coerceAtLeast(MIN_DELAY_MS))
            }
        }
    }

    /** Gibt den Decoder frei, sobald das laufende Bild fertig ist; danach wird nichts mehr abgespielt. */
    fun close() {
        CoroutineScope(Dispatchers.Default).launch {
            mutex.withLock {
                failed = true
                source.close()
            }
        }
    }

    companion object {
        /** Höchstens gut 60 Bilder je Sekunde. */
        private const val MIN_DELAY_MS = 16L

        private class NotPlayable : RuntimeException()

        /**
         * Lädt die Animation aus [data] oder, wenn der Player keine Bilddaten liefert, aus der lokalen Datei [uri]
         * oder der Bilddatei in ihrem Ordner.
         * Null bei Standbildern und bei zu großen oder kaputten Bildern.
         */
        suspend fun load(context: Context, uri: Uri?, data: ByteArray?, maxEdge: Int): CoverAnimation? = withContext(Dispatchers.IO) {
            try {
                (data ?: uri?.let { Artwork.original(context, it) })?.let { open(it, maxEdge) }?.let(::CoverAnimation)
            } catch (e: CancellationException) {
                throw e
            } catch (_: Throwable) {
                // Auch Fehler der nativen Bibliotheken und fehlender Speicher: Es bleibt beim Standbild.
                null
            }
        }

        private fun open(data: ByteArray, maxEdge: Int): FrameSource? {
            if (data.size > ImageData.MAX_BYTES) return null
            return when (AnimatedImage.detect(data)) {
                AnimatedImage.Format.Gif, AnimatedImage.Format.WebP -> system(data, maxEdge)
                AnimatedImage.Format.Png -> Apng.parse(data)?.takeIf { AnimatedImage.playable(it.width, it.height, data.size) }?.let {
                    val (w, h) = AnimatedImage.targetSize(it.width, it.height, maxEdge)
                    ApngFrames(it, w, h)
                }
                AnimatedImage.Format.Avif -> AvifFrames.open(data, maxEdge)
                AnimatedImage.Format.Jxl -> JxlFrames.open(data, maxEdge)
                null -> null
            }
        }

        private fun system(data: ByteArray, maxEdge: Int): FrameSource? {
            val drawable = ImageDecoder.decodeDrawable(ImageDecoder.createSource(ByteBuffer.wrap(data))) { decoder, info, _ ->
                val size = info.size
                // Abbrechen, bevor das Bild dekodiert wird.
                if (!info.isAnimated || !AnimatedImage.playable(size.width, size.height, data.size)) throw NotPlayable()
                val (w, h) = AnimatedImage.targetSize(size.width, size.height, maxEdge)
                decoder.setTargetSize(w, h)
            }
            return (drawable as? AnimatedImageDrawable)?.let(::SystemFrames)
        }
    }
}
