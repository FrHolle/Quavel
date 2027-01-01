package strawberrytag.android.tv

import android.graphics.Bitmap
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.BlendMode
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.graphics.drawscope.scale
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext
import strawberrytag.android.analyzer.AnalyzerFrame
import strawberrytag.android.analyzer.AnalyzerMotion
import strawberrytag.android.analyzer.AnalyzerTap
import strawberrytag.android.analyzer.BarsMotion
import strawberrytag.android.ui.rememberSystemAnimations
import kotlin.math.roundToInt
import kotlin.math.sin

/** Wie beim Analyzer im Cover: mit dem Bildschirmtakt etwa 30 Bilder in der Sekunde. */
private const val FRAME_PAUSE_MS = 20L
private const val BANDS = 24

private class FireFrame(val pixels: IntArray, val glow: Float, val bloom: IntArray?, val seconds: Double)

/** Rechnet die Flammen, solange etwas zu sehen ist. Ohne Musik brennt die Glut weiter, bei „Animationen entfernen“ steht sie still. */
@Composable
private fun rememberFire(flames: Flames, playing: Boolean, bloom: Bloom? = null): () -> FireFrame? {
    var frame by remember { mutableStateOf<FireFrame?>(null) }
    val animated = rememberSystemAnimations()
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    val motion = remember { BarsMotion(BANDS) }
    LaunchedEffect(playing, animated, lifecycle) {
        val samples = FloatArray(AnalyzerMotion.SAMPLES)
        lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
            AnalyzerTap.open()
            try {
                var last = withFrameNanos { it }
                val start = last
                do {
                    delay(FRAME_PAUSE_MS)
                    val now = withFrameNanos { it }
                    val seconds = ((now - last) / 1e9f).coerceAtMost(0.2f)
                    last = now
                    frame = withContext(Dispatchers.Default) {
                        val rate = if (playing && animated) AnalyzerTap.audible(samples) else 0
                        val levels = (motion.next(samples.takeIf { rate > 0 }, rate, seconds) as? AnalyzerFrame.Bars)?.levels
                        val pixels = flames.next(levels, seconds)
                        FireFrame(pixels, flames.glow, bloom?.of(pixels), (now - start) / 1e9)
                    }
                } while (animated)
            } finally {
                AnalyzerTap.close()
            }
        }
    }
    return { frame }
}

/** Wiederverwendetes Bild für gerechnete Pixel. */
private class PixelImage(private val columns: Int, private val rows: Int) {
    private val bitmap = Bitmap.createBitmap(columns, rows, Bitmap.Config.ARGB_8888)
    private val image = bitmap.asImageBitmap()

    fun update(pixels: IntArray): ImageBitmap {
        bitmap.setPixels(pixels, 0, columns, 0, 0, columns, rows)
        return image
    }
}

private fun DrawScope.drawInto(image: ImageBitmap, area: Rect, alpha: Float = 1f, blend: BlendMode = BlendMode.SrcOver) = drawImage(
    image, dstOffset = IntOffset(area.left.roundToInt(), area.top.roundToInt()), dstSize = IntSize(area.width.roundToInt(), area.height.roundToInt()),
    alpha = alpha.coerceIn(0f, 1f), filterQuality = FilterQuality.Low, blendMode = blend,
)

/** Nur die Flammen, für den normalen Bildschirm. */
@Composable
fun FlamePanel(playing: Boolean) {
    val flames = remember { Flames() }
    val image = remember { PixelImage(flames.columns, flames.rows) }
    val frame = rememberFire(flames, playing)
    Canvas(Modifier.fillMaxSize()) { frame()?.let { drawInto(image.update(it.pixels), Rect(Offset.Zero, size)) } }
}

private class SceneImages(scene: FireScene) {
    val wall = PixelImage(scene.width, scene.height).update(scene.wall)
    val coals = PixelImage(scene.width, scene.bedHeight).update(scene.coals)
    val embers = PixelImage(scene.width, scene.bedHeight).update(scene.embers)
}

/**
 * Breiter Kamin in einer Steinwand, die das Feuer beleuchtet. [shift] (0 bis 2) rückt das Bild ein wenig zur Seite, damit sich
 * nichts einbrennt.
 */
@Composable
fun Fireplace(playing: Boolean, shift: Int, modifier: Modifier = Modifier) {
    val flames = remember { Flames() }
    val bloom = remember { Bloom(flames) }
    val fire = remember { PixelImage(flames.columns, flames.rows) }
    val halo = remember { PixelImage(bloom.columns, bloom.rows) }
    val frame = rememberFire(flames, playing, bloom)
    val scene by produceState<SceneImages?>(null) { value = withContext(Dispatchers.Default) { SceneImages(FireScene(960, 540)) } }
    val appear by animateFloatAsState(if (scene == null) 0f else 1f, tween(1500), label = "Kamin")
    Canvas(modifier.fillMaxSize()) {
        val images = scene ?: return@Canvas
        val now = frame() ?: return@Canvas
        translate((shift - 1) * size.width * 0.006f) { drawFireplace(images, fire.update(now.pixels), now.bloom?.let(halo::update), bloom, flames, now, appear) }
    }
}

private fun DrawScope.drawFireplace(images: SceneImages, fire: ImageBitmap, halo: ImageBitmap?, bloom: Bloom, flames: Flames, now: FireFrame, appear: Float) {
    val hearth = Rect(size.width * FireScene.LEFT, size.height * FireScene.TOP, size.width * FireScene.RIGHT, size.height * FireScene.BOTTOM)
    val floor = size.height * FireScene.FLOOR
    // Etwas größer, damit beim Verrücken kein Rand frei bleibt.
    drawInto(images.wall, Rect(Offset.Zero, size).inflate(size.width * 0.008f), appear * (0.3f + 0.7f * now.glow))

    // Feuerraum: dunkles Glas, das unten die Glut aufnimmt
    drawRect(
        Brush.verticalGradient(listOf(Color(0xff060505), Color(0xff0b0605), Color(0xff2a0e05)), hearth.top, hearth.bottom), hearth.topLeft, hearth.size, appear,
    )
    val bed = Rect(hearth.left, hearth.bottom - size.height * FireScene.BED, hearth.right, hearth.bottom)
    val inset = hearth.width * 0.035f
    val burning = Rect(hearth.left + inset, hearth.top + hearth.height * 0.03f, hearth.right - inset, bed.top + bed.height * 0.62f)
    clipRect(hearth.left, hearth.top, hearth.right, hearth.bottom) {
        // Spiegelung in der Rückwand
        drawInto(fire, Rect(burning.left + inset, burning.top + burning.height * 0.18f, burning.right - inset, burning.bottom - bed.height * 0.4f), 0.16f * appear, BlendMode.Plus)
        drawInto(images.coals, bed, appear)
        drawInto(images.embers, bed, appear * (0.45f + 0.55f * now.glow), BlendMode.Plus)
        drawInto(fire, burning, appear)
        drawSparks(burning, now)
    }
    // Schmaler Stahlrahmen, innen vom Feuer angeleuchtet
    val frame = size.height * 0.007f
    drawRect(Color(0xff0a0a0b), hearth.topLeft - Offset(frame / 2, frame / 2), Size(hearth.width + frame, hearth.height + frame), appear, Stroke(frame))
    drawRect(Color(0xffff9a4a), hearth.topLeft, hearth.size, appear * (0.1f + 0.35f * now.glow), Stroke(size.height * 0.0015f))

    // Der Boden spiegelt das Feuer, zum Betrachter hin schwächer.
    clipRect(0f, floor, size.width, size.height) {
        scale(1f, -1f, Offset(0f, floor)) {
            drawInto(fire, Rect(burning.left, floor - (size.height - floor) * 1.5f, burning.right, floor), 0.2f * appear, BlendMode.Plus)
        }
        drawRect(Brush.verticalGradient(listOf(Color.Transparent, Color(0xcc000000)), floor, size.height), Offset(0f, floor), Size(size.width, size.height - floor))
    }
    if (halo != null) {
        val cellWidth = burning.width / (flames.columns / Bloom.CELL)
        val cellHeight = burning.height / (flames.rows / Bloom.CELL)
        val left = burning.left - Bloom.MARGIN * cellWidth
        val top = burning.top - Bloom.MARGIN * cellHeight
        drawInto(halo, Rect(left, top, left + bloom.columns * cellWidth, top + bloom.rows * cellHeight), 0.38f * appear, BlendMode.Plus)
    }
}

/** Funken steigen auf, schlingern und verglühen; je lauter die Musik, desto mehr. */
private fun DrawScope.drawSparks(area: Rect, now: FireFrame) {
    for (i in 0 until SPARKS) {
        val turn = now.seconds / (1.5 + 1.9 * chance(i, 1)) + chance(i, 2)
        val round = turn.toInt()
        if (chance(i, round * 3 + 5) > now.glow * 1.1f) continue
        val life = (turn - round).toFloat()
        val drift = sin(life * (5f + 6f * chance(i, round + 7)) + i) * 0.012f + (chance(i, round + 11) - 0.5f) * 0.08f * life
        val at = Offset(area.left + area.width * (0.06f + 0.88f * chance(i, round + 3) + drift), area.bottom - area.height * life * (0.55f + 0.5f * chance(i, round + 9)))
        val fade = (1f - life) * minOf(1f, life * 8f)
        val radius = size.height * (0.0011f + 0.0013f * chance(i, round + 13))
        drawCircle(Color(0xffff7a1e), radius * 3f, at, fade * 0.25f, blendMode = BlendMode.Plus)
        drawCircle(Color(0xffffd9a0), radius, at, fade, blendMode = BlendMode.Plus)
    }
}

private const val SPARKS = 42

/** Fester Zufallswert von 0 bis 1 je Funke und Durchgang. */
private fun chance(spark: Int, salt: Int): Float {
    var h = spark * 374761393 + salt * 668265263
    h = (h xor (h ushr 13)) * 1274126177
    return ((h xor (h ushr 16)) and 0xffff) / 65535f
}
