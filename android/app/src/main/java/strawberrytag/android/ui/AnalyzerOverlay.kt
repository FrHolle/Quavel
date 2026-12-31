package strawberrytag.android.ui

import android.graphics.Bitmap
import androidx.compose.foundation.Canvas
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.graphics.luminance
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext
import strawberrytag.android.analyzer.AnalyzerFrame
import strawberrytag.android.analyzer.AnalyzerMotion
import strawberrytag.android.analyzer.AnalyzerStyle
import strawberrytag.android.analyzer.AnalyzerTap

/** Wartezeit vor dem nächsten Bild; mit dem Bildschirmtakt ergibt das etwa 30 Bilder in der Sekunde. */
private const val FRAME_PAUSE_MS = 20L

/**
 * Analyzer am unteren Rand des Covers, sonst durchsichtig. Gerechnet wird nur, solange [playing] gilt und die App
 * sichtbar ist; danach klingt die Anzeige aus. Bei „Animationen entfernen“ gibt es keine.
 */
@Composable
fun AnalyzerOverlay(
    style: AnalyzerStyle,
    playing: Boolean,
    /** Rundes Cover: Balken stehen auf dem Rand der Scheibe, andere Arten weiter innen. */
    round: Boolean,
    modifier: Modifier,
) {
    if (!rememberSystemAnimations()) return
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    val meter = remember(style) { AnalyzerMotion.create(style)?.let(::Meter) } ?: return
    // Nur beim Zeichnen gelesen, damit ein neues Bild nichts neu zusammensetzt.
    var frame by remember(style) { mutableStateOf<AnalyzerFrame?>(null) }
    // Bleibt bei Pause offen: Was schon in der Tonausgabe liegt, wird beim Weiterspielen gebraucht.
    LaunchedEffect(lifecycle) {
        lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
            AnalyzerTap.open()
            try {
                awaitCancellation()
            } finally {
                AnalyzerTap.close()
            }
        }
    }
    LaunchedEffect(playing, meter, lifecycle) {
        lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
            var last = withFrameNanos { it }
            while (true) {
                delay(FRAME_PAUSE_MS)
                val now = withFrameNanos { it }
                val seconds = (now - last) / 1e9f
                last = now
                frame = withContext(Dispatchers.Default) { meter.next(playing, seconds) }
                if (!playing && frame == null) break
            }
        }
    }
    // Gezeichnet wird auf dem Cover; die dunkle Farbe des hellen Farbschemas wäre dort schlecht zu sehen.
    val accent = MaterialTheme.colorScheme.primary.let { if (it.luminance() < 0.3f) lerp(it, Color.White, 0.5f) else it }
    val sonogram = remember { SonogramBitmap() }
    Canvas(modifier) { frame?.let { drawAnalyzer(it, round, accent, sonogram) } }
}

private class Meter(private val motion: AnalyzerMotion) {
    private val samples = FloatArray(AnalyzerMotion.SAMPLES)

    /** Das nächste Bild; null, wenn nichts zu sehen ist. */
    @Synchronized
    fun next(playing: Boolean, seconds: Float): AnalyzerFrame? {
        val rate = if (playing) AnalyzerTap.audible(samples) else 0
        return motion.next(samples.takeIf { rate > 0 }, rate, seconds)
    }
}

/** Wiederverwendetes Bild für das Spektrogramm, ein Pixel je Messwert. */
internal class SonogramBitmap {
    private var bitmap: Bitmap? = null

    fun update(frame: AnalyzerFrame.Sonogram): Bitmap {
        val current = bitmap?.takeIf { it.width == frame.columns && it.height == frame.rows }
            ?: Bitmap.createBitmap(frame.columns, frame.rows, Bitmap.Config.ARGB_8888).also { bitmap = it }
        current.setPixels(frame.pixels, 0, frame.columns, 0, 0, frame.columns, frame.rows)
        return current
    }
}
