package strawberrytag.android.analyzer

import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.exp
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.roundToInt

/** Ein fertig gerechnetes Bild. Höhen reichen von 0 bis 1, [alpha] blendet das ganze Bild aus. */
sealed interface AnalyzerFrame {
    class Bars(val levels: FloatArray) : AnalyzerFrame

    /** Je Spalte die Zahl leuchtender Blöcke, dazu das Nachleuchten darüber mit seiner Stärke. */
    class Blocks(val rows: Int, val lit: IntArray, val ghosts: IntArray, val glow: FloatArray) : AnalyzerFrame

    /** [mirrored]: von der Mitte nach oben und unten. */
    class Peaks(val mirrored: Boolean, val bars: FloatArray, val peaks: FloatArray) : AnalyzerFrame

    /** [pixels] zeilenweise von oben, neueste Spalte rechts, als ARGB ohne eingerechnete Deckkraft. */
    class Sonogram(val columns: Int, val rows: Int, val pixels: IntArray, val alpha: Float) : AnalyzerFrame

    /** Auslenkung von -1 bis 1. */
    class Wave(val points: FloatArray, val alpha: Float) : AnalyzerFrame

    /** Je Farbband die Auslenkungen, älteste zuerst; [step] zählt die Bilder der Figur am Ende. */
    class Rainbow(val cat: Boolean, val bands: List<FloatArray>, val step: Int, val alpha: Float) : AnalyzerFrame
}

/** Bewegt eine Art von Bild zu Bild weiter. Zeiten gelten in Sekunden, unabhängig von der Bildrate. */
abstract class AnalyzerMotion(bands: Int) {
    private val spectrum = if (bands > 0) Spectrum(bands) else null
    private val target = FloatArray(bands)

    /** [samples] null heißt Stille: Die Anzeige klingt aus. Ergibt null, wenn nichts mehr zu sehen ist. */
    fun next(samples: FloatArray?, sampleRate: Int, seconds: Float): AnalyzerFrame? {
        if (samples != null) spectrum?.levels(samples, sampleRate, target)
        // Nach einer Unterbrechung nicht alles auf einmal nachholen.
        return step(if (samples == null) null else target, samples, seconds.coerceIn(0f, MAX_STEP_SECONDS))
    }

    /** [levels] und [samples] sind beide null oder beide vorhanden. */
    internal abstract fun step(levels: FloatArray?, samples: FloatArray?, seconds: Float): AnalyzerFrame?

    companion object {
        /** So viele Tondaten braucht [next]. */
        const val SAMPLES = 4096
        private const val MAX_STEP_SECONDS = 0.2f

        fun create(style: AnalyzerStyle): AnalyzerMotion? = when (style) {
            AnalyzerStyle.Off -> null
            AnalyzerStyle.Bars -> BarsMotion()
            AnalyzerStyle.Blocks -> BlocksMotion()
            AnalyzerStyle.Boom -> PeaksMotion(mirrored = false)
            AnalyzerStyle.Turbine -> PeaksMotion(mirrored = true)
            AnalyzerStyle.Sonogram -> SonogramMotion()
            AnalyzerStyle.WaveRubber -> WaveMotion()
            AnalyzerStyle.RainbowCat -> RainbowMotion(cat = true)
            AnalyzerStyle.RainbowComet -> RainbowMotion(cat = false)
        }
    }
}

/** Deckkraft für Arten, deren Bild bei Stille nicht von selbst verschwindet. */
internal class Fade {
    var alpha = 0f
        private set

    fun step(on: Boolean, seconds: Float) {
        alpha = if (on) min(1f, alpha + seconds / IN_SECONDS) else max(0f, alpha - seconds / OUT_SECONDS)
    }

    private companion object {
        const val IN_SECONDS = 0.2f
        const val OUT_SECONDS = 0.8f
    }
}

/** Zählt, um wie viele Schritte ein durchlaufendes Bild weiterrückt, damit das Tempo nicht von der Bildrate abhängt. */
internal class Scroll(private val perSecond: Float = 30f) {
    private var rest = 0f

    fun steps(seconds: Float): Int {
        rest += seconds * perSecond
        // Kleine Schwankungen der Bildrate nicht als doppelten oder fehlenden Schritt zeigen.
        val steps = (rest + 0.25f).toInt()
        rest -= steps
        return steps
    }
}

internal class BarsMotion(bands: Int = 28) : AnalyzerMotion(bands) {
    private val smoother = LevelSmoother(bands)

    override fun step(levels: FloatArray?, samples: FloatArray?, seconds: Float): AnalyzerFrame? {
        smoother.step(levels, seconds)
        return if (smoother.silent) null else AnalyzerFrame.Bars(smoother.levels.copyOf())
    }
}

/** Säulen aus Blöcken: springen hoch, fallen gleichmäßig, und die höchste Stelle leuchtet nach. */
internal class BlocksMotion(private val columns: Int = 32, private val rows: Int = 12) : AnalyzerMotion(columns) {
    private val heights = FloatArray(columns)
    private val ghosts = IntArray(columns)
    private val glowLeft = FloatArray(columns)

    override fun step(levels: FloatArray?, samples: FloatArray?, seconds: Float): AnalyzerFrame? {
        for (i in 0 until columns) {
            val level = levels?.get(i) ?: 0f
            heights[i] = max(level, heights[i] - seconds / FALL_SECONDS)
            glowLeft[i] = max(0f, glowLeft[i] - seconds / GLOW_SECONDS)
            if (glowLeft[i] == 0f) ghosts[i] = 0
            val lit = lit(i)
            if (lit > 0 && lit >= ghosts[i]) {
                ghosts[i] = lit
                glowLeft[i] = 1f
            }
        }
        val lit = IntArray(columns, ::lit)
        if (lit.all { it == 0 } && ghosts.all { it == 0 }) return null
        return AnalyzerFrame.Blocks(rows, lit, ghosts.copyOf(), glowLeft.copyOf())
    }

    private fun lit(column: Int) = (heights[column] * rows).roundToInt()

    private companion object {
        const val FALL_SECONDS = 0.9f
        const val GLOW_SECONDS = 1.6f
    }
}

/** Balken, die gleichmäßig fallen; die Spitze darüber bleibt kurz stehen und fällt dann immer schneller. */
internal class PeaksMotion(private val mirrored: Boolean, private val bands: Int = 40) : AnalyzerMotion(bands) {
    private val bars = FloatArray(bands)
    private val peaks = FloatArray(bands)
    private val speeds = FloatArray(bands) { SLOWEST }

    override fun step(levels: FloatArray?, samples: FloatArray?, seconds: Float): AnalyzerFrame? {
        val faster = SPEED_UP_PER_SECOND.pow(seconds)
        for (i in 0 until bands) {
            bars[i] = max(levels?.get(i) ?: 0f, bars[i] - FALL_PER_SECOND * seconds)
            if (bars[i] < 0f) bars[i] = 0f
            if (bars[i] >= peaks[i]) {
                peaks[i] = bars[i]
                speeds[i] = SLOWEST
            } else {
                peaks[i] = max(bars[i], peaks[i] - speeds[i] * seconds)
                speeds[i] *= faster
            }
        }
        return if (peaks.all { it == 0f }) null else AnalyzerFrame.Peaks(mirrored, bars.copyOf(), peaks.copyOf())
    }

    private companion object {
        const val FALL_PER_SECOND = 0.65f

        /** Anfang und Zunahme wie am Desktop, dort 0,01 Pixel und 10,3 % je Bild. */
        const val SLOWEST = 0.02f
        const val SPEED_UP_PER_SECOND = 11.6f
    }
}

/** Durchlaufendes Spektrogramm: unten die Tiefen, Stille bleibt durchsichtig. */
internal class SonogramMotion(private val columns: Int = 128, private val rows: Int = 48) : AnalyzerMotion(rows) {
    private val pixels = IntArray(columns * rows)
    private val fade = Fade()
    private val scroll = Scroll()

    override fun step(levels: FloatArray?, samples: FloatArray?, seconds: Float): AnalyzerFrame? {
        fade.step(levels != null, seconds)
        if (levels != null) {
            val steps = scroll.steps(seconds).coerceAtMost(columns)
            for (row in 0 until rows) {
                val start = row * columns
                pixels.copyInto(pixels, start, start + steps, start + columns)
                pixels.fill(color(levels[rows - 1 - row]), start + columns - steps, start + columns)
            }
        }
        if (fade.alpha == 0f) {
            pixels.fill(0)
            return null
        }
        return AnalyzerFrame.Sonogram(columns, rows, pixels.copyOf(), fade.alpha)
    }

    companion object {
        /** Der Farbverlauf am Desktop für dunkle Hintergründe, leise Stellen blenden sich hier ins Cover aus. */
        private val COLORS = intArrayOf(0x8b2c95, 0xdd4a3f, 0xffa50a, 0xfcffa4)

        fun color(level: Float): Int {
            val position = level.coerceIn(0f, 1f) * COLORS.size
            if (position < 1) return ((position * 255).roundToInt() shl 24) or COLORS[0]
            val index = min(position.toInt(), COLORS.size - 1)
            val part = position - index
            fun mix(shift: Int): Int {
                val from = COLORS[index - 1] shr shift and 0xFF
                val to = COLORS[index] shr shift and 0xFF
                return (from + (to - from) * part).roundToInt() shl shift
            }
            return (0xFF shl 24) or mix(16) or mix(8) or mix(0)
        }
    }
}

/** Die Tonwelle selbst, der Ausschnitt rund um die hörbare Stelle. */
internal class WaveMotion(private val points: Int = 256) : AnalyzerMotion(0) {
    private val wave = FloatArray(points)
    private val fade = Fade()

    override fun step(levels: FloatArray?, samples: FloatArray?, seconds: Float): AnalyzerFrame? {
        fade.step(samples != null, seconds)
        if (samples != null) {
            // Je zwei Werte zusammen: 512 Werte wie am Desktop.
            val start = samples.size / 2 - points
            for (i in 0 until points) wave[i] = ((samples[start + 2 * i] + samples[start + 2 * i + 1]) / 2).coerceIn(-1f, 1f)
        } else {
            val shrink = exp(-seconds / SHRINK_SECONDS)
            for (i in wave.indices) wave[i] *= shrink
        }
        return if (fade.alpha == 0f) null else AnalyzerFrame.Wave(wave.copyOf(), fade.alpha)
    }

    private companion object {
        const val SHRINK_SECONDS = 0.25f
    }
}

/** Regenbogen aus sechs Bändern hinter einer Figur; laute Bänder schlagen nach oben oder unten aus. */
internal class RainbowMotion(private val cat: Boolean, private val length: Int = 64) : AnalyzerMotion(BANDS) {
    private val smoother = LevelSmoother(BANDS)
    private val history = List(BANDS) { FloatArray(length) }
    private val fade = Fade()
    private val scroll = Scroll()
    private var time = 0f

    override fun step(levels: FloatArray?, samples: FloatArray?, seconds: Float): AnalyzerFrame? {
        fade.step(levels != null, seconds)
        if (fade.alpha == 0f) {
            history.forEach { it.fill(0f) }
            return null
        }
        smoother.step(levels, seconds)
        time = (time + seconds) % (STEP_SECONDS * STEPS)
        val steps = scroll.steps(seconds).coerceAtMost(length)
        history.forEachIndexed { band, line ->
            val old = line[length - 1]
            // Quadriert, damit leise Töne den Regenbogen beisammen lassen.
            val new = smoother.levels[band] * smoother.levels[band] * DIRECTIONS[band]
            line.copyInto(line, 0, steps, length)
            for (i in 1..steps) line[length - 1 - steps + i] = old + (new - old) * i / steps
        }
        return AnalyzerFrame.Rainbow(cat, history.map { it.copyOf() }, (time / STEP_SECONDS).toInt().coerceAtMost(STEPS - 1), fade.alpha)
    }

    companion object {
        const val BANDS = 6

        /** Die oberen Bänder schlagen nach oben aus, die unteren nach unten, außen am stärksten. */
        private val DIRECTIONS = FloatArray(BANDS) { -cos(PI * it / (BANDS - 1)).toFloat() }
        private const val STEP_SECONDS = 0.15f
        const val STEPS = 4
    }
}
