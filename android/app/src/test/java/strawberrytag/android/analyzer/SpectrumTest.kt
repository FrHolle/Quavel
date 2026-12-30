package strawberrytag.android.analyzer

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.sin
import kotlin.random.Random

class SpectrumTest {
    private fun sine(hz: Double, rate: Int, size: Int, amplitude: Double = 0.5) =
        FloatArray(size) { (amplitude * sin(2 * PI * hz * it / rate)).toFloat() }

    @Test
    fun fftMatchesTheDefinition() {
        val size = 64
        val random = Random(1)
        val re = FloatArray(size) { random.nextFloat() - 0.5f }
        val im = FloatArray(size) { random.nextFloat() - 0.5f }
        val expected = (0 until size).map { k ->
            var x = 0.0
            var y = 0.0
            for (n in 0 until size) {
                val a = -2 * PI * k * n / size
                x += re[n] * cos(a) - im[n] * sin(a)
                y += re[n] * sin(a) + im[n] * cos(a)
            }
            x to y
        }
        Fft(size).transform(re, im)
        for (k in 0 until size) {
            assertEquals(expected[k].first, re[k].toDouble(), 1e-4)
            assertEquals(expected[k].second, im[k].toDouble(), 1e-4)
        }
    }

    @Test
    fun aToneRaisesItsBandMost() {
        val spectrum = Spectrum(28)
        val out = FloatArray(28)
        for (rate in listOf(44_100, 48_000)) for (hz in listOf(70.0, 440.0, 3000.0, 12_000.0)) {
            // Leise genug, dass kein Balken am Anschlag steht.
            spectrum.levels(sine(hz, rate, spectrum.size, 0.05), rate, out)
            val loudest = out.indices.maxBy { out[it] }
            val expected = (0 until 28).first { hz < spectrum.edge(it + 1) }
            assertTrue("$hz Hz: Band $loudest statt $expected", abs(loudest - expected) <= if (hz < 100) 1 else 0)
            assertTrue(out[loudest] > 0.4f)
        }
    }

    @Test
    fun louderMeansHigher() {
        val spectrum = Spectrum(28)
        val quiet = FloatArray(28).also { spectrum.levels(sine(1000.0, 48_000, spectrum.size, 0.01), 48_000, it) }
        val loud = FloatArray(28).also { spectrum.levels(sine(1000.0, 48_000, spectrum.size, 0.1), 48_000, it) }
        assertTrue(loud.max() > quiet.max())
        assertTrue(loud.max() <= 1f)
    }

    @Test
    fun silenceStaysAtTheBottom() {
        val spectrum = Spectrum(28)
        val out = FloatArray(28) { 1f }
        spectrum.levels(FloatArray(spectrum.size), 44_100, out)
        assertTrue(out.all { it == 0f })
    }

    @Test
    fun bandsAboveTheSampleRateAreEmpty() {
        val spectrum = Spectrum(28)
        val out = FloatArray(28)
        spectrum.levels(sine(1000.0, 8000, spectrum.size, 1.0), 8000, out)
        for (band in 0 until 28) if (spectrum.edge(band) > 4000) assertEquals(0f, out[band], 0f)
    }

    @Test
    fun levelsRiseFastAndFallSlowly() {
        val smoother = LevelSmoother(1)
        smoother.step(floatArrayOf(1f), 0.033f)
        val up = smoother.levels[0]
        assertTrue(up > 0.5f)
        smoother.step(floatArrayOf(0f), 0.033f)
        assertTrue(smoother.levels[0] > up * 0.8f)
    }

    @Test
    fun fadesOutToSilence() {
        val smoother = LevelSmoother(2)
        smoother.step(floatArrayOf(1f, 0.5f), 1f)
        smoother.step(null, 0.1f)
        assertFalse(smoother.silent)
        repeat(20) { smoother.step(null, 0.1f) }
        assertTrue(smoother.silent)
    }

    @Test
    fun smoothingDoesNotDependOnTheFrameRate() {
        val slow = LevelSmoother(1).also { it.step(floatArrayOf(1f), 0.04f) }
        val fast = LevelSmoother(1).also { s -> repeat(4) { s.step(floatArrayOf(1f), 0.01f) } }
        assertEquals(slow.levels[0], fast.levels[0], 1e-4f)
    }
}
