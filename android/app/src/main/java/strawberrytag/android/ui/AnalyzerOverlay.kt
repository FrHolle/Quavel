package strawberrytag.android.ui

import androidx.compose.foundation.Canvas
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext
import strawberrytag.android.analyzer.AnalyzerTap
import strawberrytag.android.analyzer.LevelSmoother
import strawberrytag.android.analyzer.Spectrum
import kotlin.math.max
import kotlin.math.sqrt

private const val BANDS = 28

/** Wartezeit vor dem nächsten Bild; mit dem Bildschirmtakt ergibt das etwa 30 Bilder in der Sekunde. */
private const val FRAME_PAUSE_MS = 20L

/**
 * Balken am unteren Rand des Covers, sonst durchsichtig. Gerechnet wird nur, solange [playing] gilt und die App
 * sichtbar ist; danach klingen die Balken aus. Bei „Animationen entfernen“ gibt es keine.
 */
@Composable
fun AnalyzerOverlay(
    playing: Boolean,
    /** Rundes Cover: Die Balken stehen auf dem Rand der Scheibe. */
    round: Boolean,
    modifier: Modifier,
) {
    if (!rememberSystemAnimations()) return
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    val meter = remember { Meter() }
    // Nur beim Zeichnen gelesen, damit ein neues Bild nichts neu zusammensetzt.
    var levels by remember { mutableStateOf<FloatArray?>(null) }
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
    LaunchedEffect(playing, lifecycle) {
        lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
            var last = withFrameNanos { it }
            while (true) {
                delay(FRAME_PAUSE_MS)
                val now = withFrameNanos { it }
                val seconds = (now - last) / 1e9f
                last = now
                levels = withContext(Dispatchers.Default) { meter.next(playing, seconds) }
                if (!playing && levels == null) break
            }
        }
    }
    Canvas(modifier) { levels?.let { drawBars(it, round) } }
}

private class Meter {
    private val spectrum = Spectrum(BANDS)
    private val smoother = LevelSmoother(BANDS)
    private val samples = FloatArray(spectrum.size)
    private val target = FloatArray(BANDS)

    /** Höhen für das nächste Bild; null, wenn nichts zu sehen ist. */
    @Synchronized
    fun next(playing: Boolean, seconds: Float): FloatArray? {
        val rate = if (playing) AnalyzerTap.audible(samples) else 0
        if (rate > 0) spectrum.levels(samples, rate, target)
        smoother.step(if (rate > 0) target else null, seconds)
        return if (smoother.silent) null else smoother.levels.copyOf()
    }
}

private fun DrawScope.drawBars(levels: FloatArray, round: Boolean) {
    // Beim runden Cover nur der mittlere Teil, am Rand der Scheibe wäre kein Platz.
    val side = size.width * if (round) 0.14f else 0.06f
    val slot = (size.width - 2 * side) / levels.size
    val width = slot * 0.62f
    val highest = size.height * 0.2f
    val gap = if (round) 6.dp.toPx() else 14.dp.toPx()
    val edge = 1.dp.toPx()
    val radius = size.width / 2
    levels.forEachIndexed { i, level ->
        if (level <= 0f) return@forEachIndexed
        val center = side + slot * (i + 0.5f)
        val fromMiddle = center - radius
        val bottom = (if (round) radius + sqrt(max(0f, radius * radius - fromMiddle * fromMiddle)) else size.height) - gap
        val height = max(level * highest, width)
        // Blendet das letzte Stück aus, statt als Punkt stehen zu bleiben.
        val alpha = (level * 12).coerceAtMost(1f)
        // Dunkler Rand, damit die hellen Balken auch auf hellen Covern zu sehen sind.
        bar(center, bottom + edge, width + 2 * edge, height + 2 * edge, Color.Black.copy(alpha = 0.25f * alpha))
        bar(center, bottom, width, height, Color.White.copy(alpha = 0.7f * alpha))
    }
}

private fun DrawScope.bar(center: Float, bottom: Float, width: Float, height: Float, color: Color) = drawRoundRect(
    color, topLeft = Offset(center - width / 2, bottom - height), size = Size(width, height), cornerRadius = CornerRadius(width / 2),
)
