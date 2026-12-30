package strawberrytag.android.analyzer

import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.exp
import kotlin.math.floor
import kotlin.math.log10
import kotlin.math.log2
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.sin
import kotlin.math.sqrt

/** Schnelle Fourier-Transformation für [size] Werte (Zweierpotenz), rechnet in den übergebenen Feldern. */
class Fft(val size: Int) {
    init {
        require(size >= 2 && size.countOneBits() == 1) { "size" }
    }

    private val cosines = FloatArray(size / 2) { cos(2 * PI * it / size).toFloat() }
    private val sines = FloatArray(size / 2) { sin(2 * PI * it / size).toFloat() }

    fun transform(re: FloatArray, im: FloatArray) {
        // Werte in Bit-umgekehrte Reihenfolge bringen.
        var j = 0
        for (i in 1 until size) {
            var bit = size shr 1
            while (j and bit != 0) {
                j = j xor bit
                bit = bit shr 1
            }
            j = j xor bit
            if (i < j) {
                re[i] = re[j].also { re[j] = re[i] }
                im[i] = im[j].also { im[j] = im[i] }
            }
        }
        var length = 2
        while (length <= size) {
            val half = length / 2
            val step = size / length
            for (start in 0 until size step length) {
                for (k in 0 until half) {
                    val c = cosines[k * step]
                    val s = sines[k * step]
                    val a = start + k
                    val b = a + half
                    val x = re[b] * c + im[b] * s
                    val y = im[b] * c - re[b] * s
                    re[b] = re[a] - x
                    im[b] = im[a] - y
                    re[a] += x
                    im[a] += y
                }
            }
            length *= 2
        }
    }
}

/** Rechnet Tondaten in Balkenhöhen von 0 bis 1 um; die [bands] Bänder sind in gleichen Tonabständen verteilt. */
class Spectrum(val bands: Int, val size: Int = 4096) {
    private val fft = Fft(size)
    private val hann = FloatArray(size) { (0.5 - 0.5 * cos(2 * PI * it / size)).toFloat() }
    private val re = FloatArray(size)
    private val im = FloatArray(size)
    private val magnitudes = FloatArray(size / 2)

    /** Untere Grenze von Band [band] in Hertz; [bands] nennt die obere Grenze des letzten. */
    fun edge(band: Int): Double = LOWEST_HZ * (HIGHEST_HZ / LOWEST_HZ).pow(band.toDouble() / bands)

    fun levels(samples: FloatArray, sampleRate: Int, out: FloatArray) {
        for (i in 0 until size) {
            re[i] = samples[i] * hann[i]
            im[i] = 0f
        }
        fft.transform(re, im)
        // Ein Sinuston mit voller Aussteuerung ergibt 1.
        for (i in magnitudes.indices) magnitudes[i] = sqrt(re[i] * re[i] + im[i] * im[i]) * 4 / size
        val binHz = sampleRate.toDouble() / size
        for (band in 0 until bands) {
            val low = edge(band)
            val high = edge(band + 1)
            val center = sqrt(low * high)
            // Tiefe Bänder sind schmaler als der Abstand der Messwerte, dort zählt der Wert dazwischen.
            var peak = between(center / binHz)
            for (i in (floor(low / binHz).toInt() + 1)..min(floor(high / binHz).toInt(), magnitudes.size - 1)) {
                peak = max(peak, magnitudes[i])
            }
            // Musik wird nach oben hin leiser; ohne Ausgleich blieben die rechten Balken fast immer unten.
            val db = 20 * log10(max(peak, 1e-9f)) + TILT_DB_PER_OCTAVE * log2(center / 1000).toFloat()
            out[band] = ((db - FLOOR_DB) / (TOP_DB - FLOOR_DB)).coerceIn(0f, 1f)
        }
    }

    private fun between(position: Double): Float {
        val i = position.toInt()
        if (i + 1 >= magnitudes.size) return 0f
        val part = (position - i).toFloat()
        return magnitudes[i] * (1 - part) + magnitudes[i + 1] * part
    }

    private companion object {
        const val LOWEST_HZ = 50.0
        const val HIGHEST_HZ = 16_000.0
        const val FLOOR_DB = -62f
        const val TOP_DB = -12f
        const val TILT_DB_PER_OCTAVE = 3f
    }
}

/** Lässt die Balken schnell steigen und ruhig fallen, unabhängig von der Bildrate. */
class LevelSmoother(bands: Int) {
    val levels = FloatArray(bands)

    /** Alle Balken ganz unten. */
    val silent: Boolean get() = levels.all { it == 0f }

    /** [target] null heißt Stille: Die Balken klingen aus. */
    fun step(target: FloatArray?, seconds: Float) {
        val rise = 1 - exp(-seconds / RISE_SECONDS)
        val fall = 1 - exp(-seconds / FALL_SECONDS)
        for (i in levels.indices) {
            val goal = target?.get(i) ?: 0f
            val level = levels[i] + (goal - levels[i]) * if (goal > levels[i]) rise else fall
            levels[i] = if (goal == 0f && level < INVISIBLE) 0f else level
        }
    }

    private companion object {
        const val RISE_SECONDS = 0.04f
        const val FALL_SECONDS = 0.22f
        const val INVISIBLE = 0.005f
    }
}
