package strawberrytag.android.ui

import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.inset
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import strawberrytag.android.analyzer.AnalyzerFrame
import strawberrytag.android.analyzer.PixelFigure
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt
import kotlin.math.sqrt

/** Höhe des Analyzers, gemessen am Cover. */
private const val HEIGHT = 0.2f

/** Abstand zu den Seiten und nach unten auf einem eckigen Cover. */
private const val SIDE = 0.06f
private val FOOT = 14.dp

/** Dunkler Rand, damit helle Farben auch auf hellen Covern zu sehen sind. */
private val SHADE = Color.Black.copy(alpha = 0.25f)

/** Zeichnet ein Bild in den unteren Teil des Covers, [accent] ist die Farbe aus dem Cover. */
internal fun DrawScope.drawAnalyzer(frame: AnalyzerFrame, round: Boolean, accent: Color, sonogram: SonogramBitmap) {
    when (frame) {
        is AnalyzerFrame.Bars -> drawBars(frame, round)
        is AnalyzerFrame.Blocks -> drawBlocks(frame, area(round), accent)
        is AnalyzerFrame.Peaks -> if (frame.mirrored) drawTurbine(frame, area(round), accent) else drawBoom(frame, round, accent)
        is AnalyzerFrame.Sonogram -> drawSonogram(frame, area(round), sonogram)
        is AnalyzerFrame.Wave -> drawWave(frame, area(round), accent)
        is AnalyzerFrame.Rainbow -> drawRainbow(frame, area(round))
    }
}

/** Zeichnet wie [drawAnalyzer], nur füllt der Analyzer die ganze Fläche: Das gedachte Cover ragt ringsum darüber hinaus. */
internal fun DrawScope.drawAnalyzerFilling(frame: AnalyzerFrame, accent: Color, sonogram: SonogramBitmap) {
    // Oben Platz für die halbe Linie der Spitzen.
    val coverHeight = (size.height - 1.dp.toPx()) / HEIGHT
    val side = size.width / (1 - 2 * SIDE) * SIDE
    val foot = FOOT.toPx()
    inset(-side, size.height + foot - coverHeight, -side, -foot) { drawAnalyzer(frame, round = false, accent, sonogram) }
}

/** Fläche für Arten mit gerader Unterkante; beim runden Cover so weit oben, dass sie ganz in die Scheibe passt. */
private fun DrawScope.area(round: Boolean): Rect {
    val side = size.width * if (round) 0.15f else SIDE
    val bottom = if (round) size.height * 0.86f else size.height - FOOT.toPx()
    return Rect(side, bottom - size.height * HEIGHT, size.width - side, bottom)
}

/** Fuß eines Balkens in der Mitte [x]; beim runden Cover folgt er dem Rand der Scheibe. */
private fun DrawScope.foot(x: Float, round: Boolean): Float {
    if (!round) return size.height - FOOT.toPx()
    val radius = size.width / 2
    val fromMiddle = x - radius
    return radius + sqrt(max(0f, radius * radius - fromMiddle * fromMiddle)) - 6.dp.toPx()
}

private fun DrawScope.drawBars(frame: AnalyzerFrame.Bars, round: Boolean) {
    val side = size.width * if (round) 0.14f else SIDE
    val slot = (size.width - 2 * side) / frame.levels.size
    val width = slot * 0.62f
    val edge = 1.dp.toPx()
    frame.levels.forEachIndexed { i, level ->
        if (level <= 0f) return@forEachIndexed
        val center = side + slot * (i + 0.5f)
        val bottom = foot(center, round)
        val height = max(level * size.height * HEIGHT, width)
        // Blendet das letzte Stück aus, statt als Punkt stehen zu bleiben.
        val alpha = (level * 12).coerceAtMost(1f)
        bar(center, bottom + edge, width + 2 * edge, height + 2 * edge, SHADE.copy(alpha = SHADE.alpha * alpha))
        bar(center, bottom, width, height, Color.White.copy(alpha = 0.7f * alpha))
    }
}

private fun DrawScope.bar(center: Float, bottom: Float, width: Float, height: Float, color: Color) = drawRoundRect(
    color, topLeft = Offset(center - width / 2, bottom - height), size = Size(width, height), cornerRadius = CornerRadius(width / 2),
)

private fun DrawScope.drawBlocks(frame: AnalyzerFrame.Blocks, area: Rect, accent: Color) {
    val slot = area.width / frame.lit.size
    val row = area.height / frame.rows
    val block = Size(slot * 0.8f, row * 0.7f)
    val top = lerp(accent, Color.White, 0.75f)
    val bottom = lerp(accent, Color.White, 0.2f)
    for (column in frame.lit.indices) {
        val x = area.left + slot * column + (slot - block.width) / 2
        val lit = frame.lit[column]
        val ghost = frame.ghosts[column]
        val height = max(lit, ghost)
        if (height > 0) drawRect(SHADE, Offset(x - 1, area.bottom - height * row), Size(block.width + 2, height * row))
        for (y in 0 until height) {
            val color = when {
                y == lit - 1 -> top.copy(alpha = 0.95f)
                y < lit -> lerp(bottom, top, (y + 1f) / frame.rows).copy(alpha = 0.9f)
                else -> accent.copy(alpha = 0.35f * frame.glow[column])
            }
            drawRect(color, Offset(x, area.bottom - (y + 1) * row), block)
        }
    }
}

/** Farbverlauf der Balken am Desktop: oben weiß, nach unten dunkelblau. */
private val BOOM_TOP = Color.White
private val BOOM_BOTTOM = Color(0xFF1A1A40)

private fun DrawScope.drawBoom(frame: AnalyzerFrame.Peaks, round: Boolean, accent: Color) {
    val side = size.width * if (round) 0.14f else SIDE
    val slot = (size.width - 2 * side) / frame.bars.size
    val highest = size.height * HEIGHT
    frame.bars.forEachIndexed { i, level ->
        val x = side + slot * i
        val bottom = foot(x + slot / 2, round)
        if (level > 0f) {
            val brush = Brush.verticalGradient(listOf(BOOM_TOP, BOOM_BOTTOM), bottom - highest, bottom)
            boomBar(x, bottom - level * highest, slot * 0.8f, level * highest, brush, accent)
        }
        if (frame.peaks[i] > 0f) peak(x, bottom - frame.peaks[i] * highest, slot * 0.8f)
    }
}

private fun DrawScope.drawTurbine(frame: AnalyzerFrame.Peaks, area: Rect, accent: Color) {
    val slot = area.width / frame.bars.size
    val middle = area.center.y
    val half = area.height / 2
    val brush = Brush.verticalGradient(listOf(BOOM_TOP, BOOM_BOTTOM, BOOM_TOP), area.top, area.bottom)
    frame.bars.forEachIndexed { i, level ->
        val x = area.left + slot * i
        if (level > 0f) boomBar(x, middle - level * half, slot * 0.8f, 2 * level * half, brush, accent)
        if (frame.peaks[i] > 0f) {
            peak(x, middle - frame.peaks[i] * half, slot * 0.8f)
            peak(x, middle + frame.peaks[i] * half, slot * 0.8f)
        }
    }
}

private fun DrawScope.boomBar(x: Float, y: Float, width: Float, height: Float, brush: Brush, accent: Color) {
    drawRect(brush, Offset(x, y), Size(width, height), alpha = 0.75f)
    val line = min(1.dp.toPx(), width / 4)
    if (height > line) drawRect(accent.copy(alpha = 0.85f), Offset(x + line / 2, y + line / 2), Size(width - line, height - line), style = Stroke(line))
}

private fun DrawScope.peak(x: Float, y: Float, width: Float) {
    val line = 1.5.dp.toPx()
    drawRect(SHADE, Offset(x, y - line / 2), Size(width, line * 2))
    drawRect(Color.White.copy(alpha = 0.85f), Offset(x, y - line / 2), Size(width, line))
}

private fun DrawScope.drawSonogram(frame: AnalyzerFrame.Sonogram, area: Rect, sonogram: SonogramBitmap) = drawImage(
    sonogram.update(frame).asImageBitmap(),
    dstOffset = IntOffset(area.left.roundToInt(), area.top.roundToInt()),
    dstSize = IntSize(area.width.roundToInt(), area.height.roundToInt()),
    alpha = 0.85f * frame.alpha,
)

private fun DrawScope.drawWave(frame: AnalyzerFrame.Wave, area: Rect, accent: Color) {
    val middle = area.center.y
    val half = area.height / 2
    val step = area.width / (frame.points.size - 1)
    val path = Path().apply {
        frame.points.forEachIndexed { i, value ->
            val x = area.left + step * i
            val y = middle - value * half
            if (i == 0) moveTo(x, y) else lineTo(x, y)
        }
    }
    val light = lerp(accent, Color.White, 0.4f)
    // Wie am Desktop: Ausschläge nach unten werden röter, Grün und Blau kommen aus der Farbe der Oberfläche.
    val brush = Brush.verticalGradient(listOf(light.copy(red = 0.2f), light.copy(red = 1f)), area.top, area.bottom)
    val width = 2.dp.toPx()
    drawPath(path, Color.Black, alpha = 0.35f * frame.alpha, style = Stroke(width * 2, cap = StrokeCap.Round, join = StrokeJoin.Round))
    drawPath(path, brush, alpha = 0.95f * frame.alpha, style = Stroke(width, cap = StrokeCap.Round, join = StrokeJoin.Round))
}

private fun DrawScope.drawRainbow(frame: AnalyzerFrame.Rainbow, area: Rect) {
    val figure = if (frame.cat) PixelFigure.Cat else PixelFigure.Comet
    val pixel = area.height * 0.42f / figure.height
    val figureLeft = area.right - figure.width * pixel
    val trail = area.height * 0.36f
    val line = trail / frame.bands.size
    val swing = (area.height - trail) / 2
    // Der Regenbogen endet unter der Figur, damit keine Lücke bleibt.
    val end = figureLeft + figure.width * pixel * 0.4f
    val step = (end - area.left) / (frame.bands[0].size - 1)
    for (band in frame.bands.indices.reversed()) {
        val y = area.center.y - trail / 2 + line * (band + 0.5f)
        val path = Path().apply {
            frame.bands[band].forEachIndexed { i, value ->
                val x = area.left + step * i
                if (i == 0) moveTo(x, y + value * swing) else lineTo(x, y + value * swing)
            }
        }
        val color = Color.hsv(360f * band / frame.bands.size, 1f, 1f)
        drawPath(path, color, alpha = 0.75f * frame.alpha, style = Stroke(line * 1.05f, join = StrokeJoin.Round))
    }
    val pixels = figure.frames[frame.step % figure.frames.size]
    // Hüpft beim Laufen ein wenig.
    val top = area.center.y - figure.height * pixel / 2 - if (frame.step % 2 == 1) pixel / 2 else 0f
    pixels.forEachIndexed { i, argb ->
        if (argb != 0) drawRect(
            Color(argb), Offset(figureLeft + i % figure.width * pixel, top + i / figure.width * pixel),
            // Ein wenig größer, damit zwischen den Pixeln nichts durchscheint.
            Size(pixel + 0.5f, pixel + 0.5f), alpha = frame.alpha,
        )
    }
}
