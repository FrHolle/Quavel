package strawberrytag.android.tv

import kotlin.math.abs
import kotlin.math.exp
import kotlin.math.floor
import kotlin.math.sqrt

/** Unbewegte Teile des Kamins, einmal Pixel für Pixel gerechnet: Steinwand im Feuerschein und Glutbett. Dauert, nicht im Hauptthread aufrufen. */
internal class FireScene(val width: Int, val height: Int) {
    private val noise = Noise()

    /** Wand und Boden, wie sie bei vollem Feuer aussehen; der Feuerraum selbst bleibt schwarz. */
    val wall = IntArray(width * height)

    /** Kohlen, und getrennt davon die Glut in ihren Ritzen, damit sie mit der Musik heller werden kann. */
    val bedHeight = (height * BED).toInt()
    val coals = IntArray(width * bedHeight)
    val embers = IntArray(width * bedHeight)

    init {
        paintWall()
        paintBed()
    }

    private fun fractal(x: Float, y: Float): Float {
        var sum = 0f
        var part = 0.5f
        var scale = 1f
        repeat(5) {
            sum += part * noise.at(x * scale + it * 17f, y * scale + it * 29f)
            part *= 0.5f
            scale *= 2.03f
        }
        return sum
    }

    private fun paintWall() {
        val lights = LightRow()
        val above = FloatArray(width)
        for (y in height - 1 downTo 0) {
            val v = (y + 0.5f) / height
            val floor = v > FLOOR
            var left = 0f
            for (x in 0 until width) {
                val u = (x + 0.5f) / width
                // Schiefer: waagerecht gezogene Struktur; die Steigung zum Feuer hin macht das Relief.
                val grain = if (floor) fractal(u * 9f, v * 60f) else fractal(u * 14f, v * 17f)
                val relief = ((above[x] - grain) * 5f + (grain - left) * (if (u < 0.5f) 2f else -2f)).coerceIn(-0.6f, 0.9f)
                above[x] = grain
                left = grain
                if (u in LEFT..RIGHT && v in TOP..BOTTOM) {
                    wall[y * width + x] = BLACK
                    continue
                }
                val light = lights.at(u, v)
                val tone = if (floor) 0.28f * (0.7f + 0.6f * grain) * (1f - 0.5f * (v - FLOOR) / (1 - FLOOR)) else (0.45f + 0.75f * grain) * (1f + relief) * slab(u, v)
                val lit = tone * light
                wall[y * width + x] = rgb(lit * 0.95f + tone * 0.012f, lit * 0.50f + tone * 0.013f, lit * 0.27f + tone * 0.017f)
            }
        }
    }

    /** Große Platten mit feinen Fugen und leicht verschiedener Helligkeit. */
    private fun slab(u: Float, v: Float): Float {
        val row = floor(v / SLAB_HEIGHT)
        val along = u / SLAB_WIDTH + if (row.toInt() % 2 == 0) 0.2f else 0.7f
        val column = floor(along)
        val joint = minOf(edge(along - column) * SLAB_WIDTH * width, edge(v / SLAB_HEIGHT - row) * SLAB_HEIGHT * height)
        val tone = 0.85f + 0.3f * noise.at(column * 5f + 3f, row * 7f + 2f)
        return tone * if (joint < 1f) 0.25f else if (joint < 2f) 1.15f else 1f
    }

    private fun edge(part: Float) = minOf(part, 1 - part)

    /** Licht aus der ganzen Breite der Öffnung, mit der Entfernung schwächer. */
    private inner class LightRow {
        private val ratio = width / height.toFloat()

        fun at(u: Float, v: Float): Float {
            val dx = maxOf(LEFT + 0.06f - u, 0f, u - RIGHT + 0.06f) * ratio
            val dy = maxOf(TOP - v, 0f, v - BOTTOM)
            val inner = 1f - 0.35f * abs(u - 0.5f) * 2f
            return inner / (1f + 55f * (dx * dx * 0.8f + dy * dy))
        }
    }

    private fun paintBed() {
        val cell = height * 0.026f
        for (y in 0 until bedHeight) {
            for (x in 0 until width) {
                val px = x / cell
                val py = y / (cell * 0.6f)
                var first = 9f
                var second = 9f
                var tone = 0f
                var lift = 0f
                for (cy in floor(py).toInt() - 1..floor(py).toInt() + 1) for (cx in floor(px).toInt() - 1..floor(px).toInt() + 1) {
                    val dx = cx + 0.15f + 0.7f * noise.at(cx * 3f + 1f, cy * 5f + 2f) - px
                    val dy = cy + 0.15f + 0.7f * noise.at(cx * 7f + 4f, cy * 3f + 8f) - py
                    val distance = sqrt(dx * dx + dy * dy)
                    if (distance < first) {
                        second = first
                        first = distance
                        tone = noise.at(cx * 11f + 5f, cy * 13f + 1f)
                        lift = dy
                    } else if (distance < second) second = distance
                }
                val gap = second - first
                val top = (bedHeight * (0.1f + 0.35f * noise.at(x / (cell * 1.4f), 3f)))
                val cover = ((y - top) / 2f).coerceIn(0f, 1f)
                val stone = (0.05f + 0.16f * tone) * (1f + 1.3f * lift).coerceIn(0.15f, 2f) * (gap * 4f).coerceIn(0f, 1f)
                val at = y * width + x
                coals[at] = ((cover * 255).toInt() shl 24) or (rgb(stone * 1.25f, stone * 0.72f, stone * 0.5f) and 0xffffff)
                val warm = fractal(x / (cell * 3.2f), y / (cell * 2f) + 11f)
                val heat = (exp(-gap * 7f) * (0.25f + 1.5f * warm) + (warm - 0.5f).coerceAtLeast(0f) * 0.9f) * cover
                embers[at] = rgb(heat * 1.15f, heat * heat * 0.62f, heat * heat * heat * 0.22f)
            }
        }
    }

    companion object {
        // Öffnung, Boden und Glutbett als Anteile am Bildschirm.
        const val LEFT = 0.115f
        const val RIGHT = 0.885f
        const val TOP = 0.285f
        const val BOTTOM = 0.745f
        const val FLOOR = 0.815f
        const val BED = 0.085f
        private const val SLAB_WIDTH = 0.31f
        private const val SLAB_HEIGHT = 0.272f
        private const val BLACK = 0xff000000.toInt()

        private fun rgb(r: Float, g: Float, b: Float): Int =
            BLACK or (byte(r) shl 16) or (byte(g) shl 8) or byte(b)

        private fun byte(value: Float) = (value * 255).toInt().coerceIn(0, 255)
    }
}

/** Lichthof um die Flammen: ihr Bild stark verkleinert und weichgezeichnet, ringsum mit Rand zum Auslaufen. */
internal class Bloom(private val flames: Flames) {
    val columns = flames.columns / CELL + 2 * MARGIN
    val rows = flames.rows / CELL + 2 * MARGIN
    private val channels = Array(3) { FloatArray(columns * rows) }
    private val spare = FloatArray(columns * rows)

    fun of(pixels: IntArray): IntArray {
        channels.forEach { it.fill(0f) }
        for (y in 0 until flames.rows / CELL * CELL) for (x in 0 until flames.columns / CELL * CELL) {
            val color = pixels[y * flames.columns + x]
            val alpha = (color ushr 24) / (255f * 255f * CELL * CELL)
            val at = (y / CELL + MARGIN) * columns + x / CELL + MARGIN
            for (c in 0..2) channels[c][at] += (color ushr (16 - 8 * c) and 0xff) * alpha
        }
        for (channel in channels) repeat(2) { blur(channel, 1, columns); blur(channel, columns, rows) }
        return IntArray(columns * rows) { i ->
            (0..2).fold(0xff) { color, c -> (color shl 8) or (channels[c][i] * 255).toInt().coerceIn(0, 255) }
        }
    }

    /** Mittel über fünf Nachbarn in einer Richtung; am Rand bleibt es schwarz. */
    private fun blur(values: FloatArray, step: Int, length: Int) {
        values.copyInto(spare)
        val lines = values.size / length
        for (line in 0 until lines) {
            val start = if (step == 1) line * length else line
            for (i in 0 until length) {
                var sum = 0f
                for (d in -2..2) if (i + d in 0 until length) sum += spare[start + (i + d) * step]
                values[start + i * step] = if (i == 0 || i == length - 1) 0f else sum / 5f
            }
        }
    }

    companion object {
        const val CELL = 8
        const val MARGIN = 8
    }
}
