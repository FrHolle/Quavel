package strawberrytag.android.tv

import android.graphics.Bitmap
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.BlendMode
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Canvas
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.CanvasDrawScope
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.LayoutDirection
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
import kotlin.random.Random

/** Wie beim Analyzer im Cover: mit dem Bildschirmtakt etwa 30 Bilder in der Sekunde. */
private const val FRAME_PAUSE_MS = 20L
private const val BANDS = 24

private class FireFrame(val pixels: IntArray, val glow: Float)

/** Rechnet die Flammen, solange etwas zu sehen ist. Ohne Musik brennt die Glut weiter, bei „Animationen entfernen“ steht sie still. */
@Composable
private fun rememberFire(flames: Flames, playing: Boolean): () -> FireFrame? {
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
                do {
                    delay(FRAME_PAUSE_MS)
                    val now = withFrameNanos { it }
                    val seconds = ((now - last) / 1e9f).coerceAtMost(0.2f)
                    last = now
                    frame = withContext(Dispatchers.Default) {
                        val rate = if (playing && animated) AnalyzerTap.audible(samples) else 0
                        val levels = (motion.next(samples.takeIf { rate > 0 }, rate, seconds) as? AnalyzerFrame.Bars)?.levels
                        FireFrame(flames.next(levels, seconds), flames.glow)
                    }
                } while (animated)
            } finally {
                AnalyzerTap.close()
            }
        }
    }
    return { frame }
}

private class FlameBitmap(flames: Flames) {
    private val bitmap = Bitmap.createBitmap(flames.columns, flames.rows, Bitmap.Config.ARGB_8888)
    private val image = bitmap.asImageBitmap()

    fun update(pixels: IntArray): ImageBitmap {
        bitmap.setPixels(pixels, 0, bitmap.width, 0, 0, bitmap.width, bitmap.height)
        return image
    }
}

private fun DrawScope.drawFlames(image: ImageBitmap, area: Rect) = drawImage(
    image, dstOffset = IntOffset(area.left.toInt(), area.top.toInt()), dstSize = IntSize(area.width.toInt(), area.height.toInt()),
    filterQuality = FilterQuality.Low,
)

/** Nur die Flammen, für den normalen Bildschirm. */
@Composable
fun FlamePanel(playing: Boolean) {
    val flames = remember { Flames() }
    val bitmap = remember { FlameBitmap(flames) }
    val frame = rememberFire(flames, playing)
    androidx.compose.foundation.Canvas(Modifier.fillMaxSize()) {
        frame()?.let { drawFlames(bitmap.update(it.pixels), Rect(Offset.Zero, size)) }
    }
}

/** Gemauerter Kamin über den ganzen Bildschirm. [shift] rückt ihn ein wenig zur Seite, damit sich nichts einbrennt. */
@Composable
fun Fireplace(playing: Boolean, shift: Int, modifier: Modifier = Modifier) {
    val flames = remember { Flames() }
    val bitmap = remember { FlameBitmap(flames) }
    val frame = rememberFire(flames, playing)
    androidx.compose.foundation.layout.Spacer(
        modifier.fillMaxSize().drawWithCache {
            val moved = (shift - 1) * size.width * 0.01f
            val hearth = Rect(size.width * 0.24f + moved, size.height * 0.34f, size.width * 0.76f + moved, size.height * 0.88f)
            // Die Steine ändern sich nicht und werden nur einmal gezeichnet.
            val stones = ImageBitmap(size.width.toInt().coerceAtLeast(1), size.height.toInt().coerceAtLeast(1))
            CanvasDrawScope().draw(Density(density), LayoutDirection.Ltr, Canvas(stones), size) { drawStones(hearth) }
            val center = Offset(hearth.center.x, hearth.bottom - hearth.height * 0.2f)
            val light = Brush.radialGradient(
                0f to Color(0xffff8a2a), 0.35f to Color(0x99e0561a), 0.7f to Color(0x33a03008), 1f to Color.Transparent,
                center = center, radius = size.width * 0.5f,
            )
            onDrawBehind {
                drawImage(stones)
                val now = frame() ?: return@onDrawBehind
                drawRect(light, alpha = 0.08f + 0.3f * now.glow, blendMode = BlendMode.Plus)
                clipRect(hearth.left, hearth.top, hearth.right, hearth.bottom) {
                    val side = hearth.width * 0.03f
                    drawFlames(bitmap.update(now.pixels), Rect(hearth.left + side, hearth.top, hearth.right - side, hearth.bottom))
                }
                drawLog(hearth, 0.16f, 0.84f, 0.935f, -1.5f, now.glow)
            }
        },
    )
}

private fun DrawScope.drawStones(hearth: Rect) {
    val random = Random(4)
    fun bricks(area: Rect, rows: Int, light: Float) = clipRect(area.left, area.top, area.right, area.bottom) {
        val height = area.height / rows
        val width = height * 2.6f
        val gap = height * 0.07f
        for (row in 0 until rows) {
            var x = area.left - if (row % 2 == 0) 0f else width / 2
            while (x < area.right) {
                val tone = light * (0.8f + 0.4f * random.nextFloat())
                drawRoundRect(
                    Color(0.37f * tone, 0.17f * tone, 0.12f * tone), Offset(x + gap, area.top + row * height + gap),
                    Size(width - 2 * gap, height - 2 * gap), CornerRadius(height * 0.08f),
                )
                x += width
            }
        }
    }
    drawRect(Color.Black)
    val wall = Rect(hearth.left - size.width * 0.11f, hearth.top - size.height * 0.09f, hearth.right + size.width * 0.11f, hearth.bottom)
    drawRect(Color(0xff15100e), wall.topLeft, wall.size)
    bricks(wall, 12, 0.9f)
    // Feuerraum mit rußiger Rückwand
    drawRect(Color(0xff050302), hearth.topLeft, hearth.size)
    bricks(hearth, 9, 0.22f)
    drawRect(Brush.verticalGradient(listOf(Color(0xe6000000), Color.Transparent), hearth.top, hearth.bottom), hearth.topLeft, hearth.size)
    // Sims und Bodenplatte
    val beam = size.height * 0.055f
    drawRoundRect(
        Brush.verticalGradient(listOf(Color(0xff4a2c18), Color(0xff24140a)), wall.top - beam, wall.top),
        Offset(wall.left - size.width * 0.025f, wall.top - beam), Size(wall.width + size.width * 0.05f, beam), CornerRadius(beam * 0.15f),
    )
    drawRect(
        Brush.verticalGradient(listOf(Color(0xff2c2522), Color(0xff0c0a09)), wall.bottom, wall.bottom + beam),
        Offset(wall.left - size.width * 0.04f, wall.bottom), Size(wall.width + size.width * 0.08f, beam),
    )
    // Zu den Seiten hin verliert sich das Licht.
    drawRect(
        Brush.radialGradient(0.35f to Color.Transparent, 1f to Color(0xd9000000), center = hearth.center, radius = size.width * 0.5f),
    )
    drawLog(hearth, 0.12f, 0.62f, 0.84f, 9f, 0.3f)
    drawLog(hearth, 0.38f, 0.88f, 0.84f, -10f, 0.3f)
}

/** Holzscheit mit glühender Unterseite; [from], [to] und [at] sind Anteile am Feuerraum. */
private fun DrawScope.drawLog(hearth: Rect, from: Float, to: Float, at: Float, degrees: Float, glow: Float) {
    val thick = hearth.height * 0.11f
    val left = hearth.left + hearth.width * from
    val length = hearth.width * (to - from)
    val top = hearth.top + hearth.height * at - thick / 2
    rotate(degrees, Offset(left + length / 2, top + thick / 2)) {
        drawRoundRect(
            Brush.verticalGradient(listOf(Color(0xff3a2113), Color(0xff1a0d07), Color(0xff0a0503)), top, top + thick),
            Offset(left, top), Size(length, thick), CornerRadius(thick / 2),
        )
        for (i in 0 until 9) {
            val x = left + length * (0.08f + 0.095f * i)
            drawLine(
                Color(1f, 0.32f + 0.25f * glow, 0.05f, 0.25f + 0.6f * glow), Offset(x, top + thick * (0.35f + 0.1f * (i % 3))),
                Offset(x + length * 0.055f, top + thick * (0.42f + 0.13f * ((i + 1) % 3))), thick * 0.05f,
            )
        }
        drawCircle(Color(0xff6b4528), thick * 0.46f, Offset(left + length - thick * 0.48f, top + thick / 2))
        drawCircle(Color(0xff3d2413), thick * 0.28f, Offset(left + length - thick * 0.48f, top + thick / 2))
    }
}
