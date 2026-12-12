package strawberrytag.android.tagging

import java.util.Base64
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.ln
import kotlin.math.roundToInt
import kotlin.math.sin
import kotlin.math.sqrt

/**
 * Audio-Fingerabdruck im Chromaprint-Format (Algorithmus 2, Standard von fpcalc), wie ihn der Desktop
 * über libchromaprint für AcoustID berechnet. Reines Kotlin, damit die App keine native Bibliothek braucht.
 *
 * Eingabe: Mono, 16 bit, [SAMPLE_RATE] Hz. [Resampler] wandelt andere Raten um.
 * Ablauf: Hamming-Fenster + FFT → Chroma (12 Halbtöne) → Glättung über 5 Frames → Normierung →
 * 16 Klassifikatoren auf dem Integralbild → je Frame ein 32-bit-Wert.
 */
class Chromaprint {
    private val window = DoubleArray(FRAME) { (0.54 - 0.46 * cos(2 * PI * it / (FRAME - 1))) / 32767.0 }
    private val buffer = ShortArray(FRAME)
    private var buffered = 0
    private val re = DoubleArray(FRAME)
    private val im = DoubleArray(FRAME)
    private val chromaRing = Array(5) { DoubleArray(12) }
    private var chromaCount = 0

    // Integralbild der geglätteten Chroma-Zeilen: Zeile r enthält die Summen über Zeilen 0..r-1.
    private val integral = ArrayList<DoubleArray>().apply { add(DoubleArray(13)) }
    private val result = ArrayList<Int>()

    fun feed(samples: ShortArray, count: Int = samples.size) {
        var i = 0
        while (i < count) {
            val n = minOf(FRAME - buffered, count - i)
            System.arraycopy(samples, i, buffer, buffered, n)
            buffered += n; i += n
            if (buffered == FRAME) {
                processFrame()
                // Die nächsten Frames überlappen: um HOP weiterschieben.
                System.arraycopy(buffer, HOP, buffer, 0, FRAME - HOP)
                buffered = FRAME - HOP
            }
        }
    }

    /** Die rohen 32-bit-Werte bis hierher. */
    fun raw(): IntArray = result.toIntArray()

    /** Komprimiert und Base64-kodiert, wie chromaprint_get_fingerprint und fpcalc es liefern. */
    fun encoded(): String = encode(raw())

    private fun processFrame() {
        for (k in 0 until FRAME) { re[k] = buffer[k] * window[k]; im[k] = 0.0 }
        fft(re, im)
        val chroma = chromaRing[chromaCount % 5]
        chroma.fill(0.0)
        for (k in MIN_INDEX until MAX_INDEX) chroma[NOTES[k - MIN_INDEX]] += re[k] * re[k] + im[k] * im[k]
        chromaCount++
        if (chromaCount < 5) return
        val row = DoubleArray(12)
        for (j in 0 until 5) {
            val c = chromaRing[(chromaCount - 5 + j) % 5]
            for (b in 0 until 12) row[b] += c[b] * FILTER[j]
        }
        var norm = 0.0
        for (v in row) norm += v * v
        norm = sqrt(norm)
        if (norm < 0.01) row.fill(0.0) else for (b in 0 until 12) row[b] /= norm
        addRow(row)
    }

    private fun addRow(row: DoubleArray) {
        val last = integral.last()
        val next = DoubleArray(13)
        var sum = 0.0
        for (c in 0 until 12) { sum += row[c]; next[c + 1] = last[c + 1] + sum }
        integral += next
        val rows = integral.size - 1
        if (rows >= MAX_WIDTH) result += subFingerprint(rows - MAX_WIDTH)
    }

    private fun area(r1: Int, c1: Int, r2: Int, c2: Int): Double =
        integral[r2][c2] - integral[r1][c2] - integral[r2][c1] + integral[r1][c1]

    private fun subFingerprint(x: Int): Int {
        var bits = 0
        for (cl in CLASSIFIERS) {
            val y = cl.y; val w = cl.width; val h = cl.height
            val v = when (cl.type) {
                0 -> cmp(area(x, y, x + w, y + h), 0.0)
                1 -> { val h2 = h / 2; cmp(area(x, y + h2, x + w, y + h), area(x, y, x + w, y + h2)) }
                2 -> { val w2 = w / 2; cmp(area(x + w2, y, x + w, y + h), area(x, y, x + w2, y + h)) }
                3 -> {
                    val w2 = w / 2; val h2 = h / 2
                    cmp(
                        area(x, y + h2, x + w2, y + h) + area(x + w2, y, x + w, y + h2),
                        area(x, y, x + w2, y + h2) + area(x + w2, y + h2, x + w, y + h),
                    )
                }
                4 -> { val h3 = h / 3; cmp(area(x, y + h3, x + w, y + 2 * h3), area(x, y, x + w, y + h3) + area(x, y + 2 * h3, x + w, y + h)) }
                else -> { val w3 = w / 3; cmp(area(x + w3, y, x + 2 * w3, y + h), area(x, y, x + w3, y + h) + area(x + 2 * w3, y, x + w, y + h)) }
            }
            val q = if (v < cl.t1) (if (v < cl.t0) 0 else 1) else (if (v < cl.t2) 2 else 3)
            bits = (bits shl 2) or GRAY[q]
        }
        return bits
    }

    private class Classifier(val type: Int, val y: Int, val height: Int, val width: Int, val t0: Double, val t1: Double, val t2: Double)

    companion object {
        const val SAMPLE_RATE = 11025
        private const val FRAME = 4096
        private const val HOP = FRAME / 3
        private const val ALGORITHM = 1
        private val MIN_INDEX = maxOf(1, (FRAME * 28.0 / SAMPLE_RATE).roundToInt())
        private val MAX_INDEX = minOf(FRAME / 2, (FRAME * 3520.0 / SAMPLE_RATE).roundToInt())
        private val NOTES = IntArray(MAX_INDEX - MIN_INDEX) {
            val freq = (it + MIN_INDEX).toDouble() * SAMPLE_RATE / FRAME
            val octave = ln(freq / (440.0 / 16.0)) / ln(2.0)
            (12 * (octave - floor(octave))).toInt()
        }
        private val FILTER = doubleArrayOf(0.25, 0.75, 1.0, 0.75, 0.25)
        private val GRAY = intArrayOf(0, 1, 3, 2)
        private fun cmp(a: Double, b: Double) = ln((1.0 + a) / (1.0 + b))

        private val CLASSIFIERS = arrayOf(
            Classifier(0, 4, 3, 15, 1.98215, 2.35817, 2.63523),
            Classifier(4, 4, 6, 15, -1.03809, -0.651211, -0.282167),
            Classifier(1, 0, 4, 16, -0.298702, 0.119262, 0.558497),
            Classifier(3, 8, 2, 12, -0.105439, 0.0153946, 0.135898),
            Classifier(3, 4, 4, 8, -0.142891, 0.0258736, 0.200632),
            Classifier(4, 0, 3, 5, -0.826319, -0.590612, -0.368214),
            Classifier(1, 2, 2, 9, -0.557409, -0.233035, 0.0534525),
            Classifier(2, 7, 3, 4, -0.0646826, 0.00620476, 0.0784847),
            Classifier(2, 6, 2, 16, -0.192387, -0.029699, 0.215855),
            Classifier(2, 1, 3, 2, -0.0397818, -0.00568076, 0.0292026),
            Classifier(5, 10, 1, 15, -0.53823, -0.369934, -0.190235),
            Classifier(3, 6, 2, 10, -0.124877, 0.0296483, 0.139239),
            Classifier(2, 1, 1, 14, -0.101475, 0.0225617, 0.231971),
            Classifier(3, 5, 6, 4, -0.0799915, -0.00729616, 0.063262),
            Classifier(1, 9, 2, 12, -0.272556, 0.019424, 0.302559),
            Classifier(3, 4, 2, 14, -0.164292, -0.0321188, 0.0846339),
        )
        private val MAX_WIDTH = CLASSIFIERS.maxOf { it.width }

        private val COS = DoubleArray(FRAME / 2) { cos(-2 * PI * it / FRAME) }
        private val SIN = DoubleArray(FRAME / 2) { sin(-2 * PI * it / FRAME) }

        /** Radix-2-FFT in place, Länge [FRAME]. */
        private fun fft(re: DoubleArray, im: DoubleArray) {
            val n = re.size
            var j = 0
            for (i in 1 until n) {
                var bit = n shr 1
                while (j and bit != 0) { j = j xor bit; bit = bit shr 1 }
                j = j xor bit
                if (i < j) {
                    var t = re[i]; re[i] = re[j]; re[j] = t
                    t = im[i]; im[i] = im[j]; im[j] = t
                }
            }
            var len = 2
            while (len <= n) {
                val step = n / len
                val half = len / 2
                var i = 0
                while (i < n) {
                    for (k in 0 until half) {
                        val wr = COS[k * step]; val wi = SIN[k * step]
                        val a = i + k; val b = a + half
                        val xr = re[b] * wr - im[b] * wi
                        val xi = re[b] * wi + im[b] * wr
                        re[b] = re[a] - xr; im[b] = im[a] - xi
                        re[a] += xr; im[a] += xi
                    }
                    i += len
                }
                len = len shl 1
            }
        }

        /**
         * Komprimierung wie FingerprintCompressor: XOR mit dem Vorgänger, Positionen der gesetzten Bits
         * als Abstände (3 bit, ab 7 mit 5 bit Zusatz), Kopf aus Algorithmus und Länge, Base64 ohne Padding.
         */
        fun encode(fp: IntArray): String {
            val normal = ArrayList<Int>()
            val exceptional = ArrayList<Int>()
            for (i in fp.indices) {
                var x = if (i == 0) fp[0] else fp[i] xor fp[i - 1]
                var bit = 1; var lastBit = 0
                while (x != 0) {
                    if (x and 1 != 0) {
                        val value = bit - lastBit
                        if (value >= 7) { normal += 7; exceptional += value - 7 } else normal += value
                        lastBit = bit
                    }
                    x = x ushr 1
                    bit++
                }
                normal += 0
            }
            val out = java.io.ByteArrayOutputStream()
            out.write(ALGORITHM); out.write(fp.size shr 16 and 255); out.write(fp.size shr 8 and 255); out.write(fp.size and 255)
            pack(normal, 3, out)
            pack(exceptional, 5, out)
            return Base64.getUrlEncoder().withoutPadding().encodeToString(out.toByteArray())
        }

        private fun pack(values: List<Int>, bits: Int, out: java.io.ByteArrayOutputStream) {
            var acc = 0; var n = 0
            for (v in values) {
                acc = acc or (v shl n); n += bits
                while (n >= 8) { out.write(acc and 255); acc = acc ushr 8; n -= 8 }
            }
            if (n > 0) out.write(acc and 255)
        }
    }
}

/**
 * Wandelt Mono-PCM einer beliebigen Rate in [Chromaprint.SAMPLE_RATE] um: gefensterter Sinc-Tiefpass
 * (Grenze 80 % der Ziel-Nyquistfrequenz wie bei libchromaprint), damit keine Spiegelfrequenzen in die Chroma geraten.
 * Polyphasen-Filter: Die Gewichte für [PHASES] Bruchteile einer Eingabeprobe sind vorberechnet und normiert,
 * je Ausgabeprobe bleibt nur eine Multiplikations-Schleife (sonst dauerte ein Lied auf dem Handy Minuten).
 */
class Resampler(private val inRate: Int, private val outRate: Int = Chromaprint.SAMPLE_RATE) {
    private val ratio = inRate.toDouble() / outRate
    private val cutoff = 0.8 * minOf(1.0, 1.0 / ratio)
    private val half = (8 / cutoff).toInt().coerceAtLeast(8)
    private val taps = 2 * half
    private val filters = Array(PHASES + 1) { p ->
        val frac = p.toDouble() / PHASES
        val f = DoubleArray(taps) { j ->
            val d = frac + half - 1 - j   // Abstand Ausgabezeitpunkt – Eingabeprobe
            val x = d * cutoff
            val sinc = if (x == 0.0) 1.0 else sin(PI * x) / (PI * x)
            sinc * (0.5 + 0.5 * cos(PI * d / half))
        }
        val sum = f.sum()
        for (j in f.indices) f[j] /= sum
        f
    }

    // Vorlauf aus Stille, damit der Filter am Anfang keine negativen Indizes braucht.
    private var history = ShortArray(half)
    private var start = -half.toLong()   // Eingabeindex von history[0]
    private var nextOut = 0L

    /** Neue Eingabe; liefert die fertigen Ausgabeproben. */
    fun process(input: ShortArray, count: Int = input.size): ShortArray {
        if (inRate == outRate) return input.copyOf(count)
        history = history + input.copyOf(count)
        val end = start + history.size
        val out = ShortArray(maxOf(0, (end / ratio - nextOut).toInt() + 1))
        var n = 0
        while (n < out.size) {
            val center = nextOut * ratio
            var ci = floor(center).toLong()
            var phase = ((center - ci) * PHASES).roundToInt()
            if (phase == PHASES) { ci++; phase = 0 }
            if (ci + half >= end) break
            val f = filters[phase]
            val base = (ci - half + 1 - start).toInt()
            var sum = 0.0
            for (j in 0 until taps) sum += history[base + j] * f[j]
            out[n++] = sum.roundToInt().coerceIn(-32768, 32767).toShort()
            nextOut++
        }
        // Nur so viel Verlauf behalten, wie der nächste Filter braucht.
        val keepFrom = floor(nextOut * ratio).toLong() - half
        val drop = (keepFrom - start).toInt().coerceIn(0, history.size)
        if (drop > 0) { history = history.copyOfRange(drop, history.size); start += drop }
        return if (n == out.size) out else out.copyOf(n)
    }

    private companion object {
        const val PHASES = 256
    }
}
