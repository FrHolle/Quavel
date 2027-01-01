package strawberrytag.android.tv

import kotlin.math.floor
import kotlin.math.pow
import kotlin.math.sin
import kotlin.random.Random

/**
 * Flammen als Analyzer: Über jedem Frequenzband schlagen sie so hoch, wie es laut ist, links die tiefen Töne. Gerechnet wird ein
 * kleines Bild, das beim Zeichnen weich vergrößert wird; die Bewegung kommt aus einem Rauschmuster, das nach oben zieht.
 */
class Flames(val columns: Int = 208, val rows: Int = 88) {
    private val noise = Noise()
    private val heights = FloatArray(columns)
    private val buffers = Array(2) { IntArray(columns * rows) }
    private var current = 0
    private var time = 0f

    /** Helligkeit des Feuers, 0 bis 1, für den Schein auf den Steinen. */
    var glow = 0f
        private set

    /** Das nächste Bild, oberste Zeile zuerst. Ohne [levels] brennt nur eine kleine Glut. Das vorige Bild bleibt dabei unverändert. */
    fun next(levels: FloatArray?, seconds: Float): IntArray {
        time = (time + seconds) % LOOP_SECONDS
        for (x in 0 until columns) heights[x] = height(levels, x) * rows
        glow = (0.25f + 0.9f * (levels?.average()?.toFloat() ?: 0f) + 0.12f * (noise.at(time * 5f, 7f) - 0.5f)).coerceIn(0f, 1f)
        current = 1 - current
        val out = buffers[current]
        for (row in 0 until rows) {
            val up = (rows - 1 - row).toFloat()
            // Unten kommen die Flammen weich aus der Glut, statt auf einer Kante zu stehen.
            val rise = ((up + 0.5f) / SOFT_ROWS).coerceAtMost(1f)
            for (x in 0 until columns) {
                val sway = (noise.at(x * 0.035f, up * 0.035f - time * 3f) - 0.5f) * up * 0.4f + (noise.at(x * 0.11f + 9f, up * 0.09f - time * 6f) - 0.5f) * up * 0.1f
                val height = heightAt(x + sway)
                val tongue = noise.at((x + sway) * 0.12f + 31f, up * 0.03f - time * 4f)
                val fine = noise.at((x + sway) * 0.28f + 57f, up * 0.075f - time * 9f)
                val part = up / (height * (0.35f + 0.85f * tongue + 0.25f * fine))
                // Auch zu den Seiten hin laufen sie aus.
                val side = ((minOf(x, columns - 1 - x) + 0.5f) / SOFT_COLUMNS).coerceAtMost(1f)
                out[row * columns + x] = color((1f - part - 0.3f * part * (1f - fine)) * rise * side)
            }
        }
        return out
    }

    private fun heightAt(x: Float): Float {
        val at = x.coerceIn(0f, columns - 1.001f)
        val left = at.toInt()
        return heights[left] + (heights[left + 1] - heights[left]) * (at - left)
    }

    /** Anteil der Bildhöhe, zwischen den Bändern weich, zum Rand hin niedriger. */
    private fun height(levels: FloatArray?, x: Int): Float {
        val place = (x + 0.5f) / columns
        val edge = sin(Math.PI * place).toFloat().pow(0.35f)
        if (levels == null || levels.isEmpty()) return EMBERS * edge
        val at = (place * levels.size - 0.5f).coerceIn(0f, levels.size - 1f)
        val low = at.toInt()
        val mix = (at - low).let { it * it * (3 - 2 * it) }
        val level = levels[low] * (1 - mix) + levels[minOf(low + 1, levels.size - 1)] * mix
        return (EMBERS + (1f - EMBERS) * level.coerceIn(0f, 1f).pow(0.75f)) * edge
    }

    private companion object {
        const val EMBERS = 0.1f
        const val SOFT_ROWS = 5f
        const val SOFT_COLUMNS = 14f

        /** Danach beginnt die Zeit von vorn, damit die Genauigkeit über Stunden nicht nachlässt. Alle Geschwindigkeiten sind ganzzahlig. */
        const val LOOP_SECONDS = Noise.SIZE.toFloat()

        private val STOPS = floatArrayOf(0f, 0.12f, 0.35f, 0.65f, 1f)
        private val COLORS = intArrayOf(0x00801000, 0x50b42408, 0xb4f0600c.toInt(), 0xf0ffa42c.toInt(), 0xffffe2a0.toInt())
        private val PALETTE = IntArray(256) { i ->
            val heat = i / 255f
            val stop = (1 until STOPS.size).first { heat <= STOPS[it] }
            val mix = (heat - STOPS[stop - 1]) / (STOPS[stop] - STOPS[stop - 1])
            listOf(24, 16, 8, 0).fold(0) { color, shift ->
                val from = COLORS[stop - 1] ushr shift and 0xff
                val to = COLORS[stop] ushr shift and 0xff
                color or ((from + (to - from) * mix).toInt() shl shift)
            }
        }

        fun color(heat: Float): Int = if (heat <= 0f) 0 else PALETTE[(heat * 255).toInt().coerceAtMost(255)]
    }
}

/** Weiches Zufallsmuster, das sich nach [SIZE] Schritten ohne Kante wiederholt. Werte von 0 bis 1. */
internal class Noise {
    private val values = Random(1).let { random -> FloatArray(SIZE * SIZE) { random.nextFloat() } }

    fun at(x: Float, y: Float): Float {
        val left = floor(x).toInt()
        val top = floor(y).toInt()
        val u = (x - left).let { it * it * (3 - 2 * it) }
        val v = (y - top).let { it * it * (3 - 2 * it) }
        val x0 = left and MASK
        val x1 = left + 1 and MASK
        val y0 = (top and MASK) * SIZE
        val y1 = (top + 1 and MASK) * SIZE
        val upper = values[y0 + x0] + (values[y0 + x1] - values[y0 + x0]) * u
        val lower = values[y1 + x0] + (values[y1 + x1] - values[y1 + x0]) * u
        return upper + (lower - upper) * v
    }

    companion object {
        const val SIZE = 64
        private const val MASK = SIZE - 1
    }
}
