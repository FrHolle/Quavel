package strawberrytag.android.analyzer

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.sin

class AnalyzerMotionTest {
    private val frame = 0.033f
    private val noise = FloatArray(AnalyzerMotion.SAMPLES)

    private fun AnalyzerMotion.at(level: Float, bands: Int, seconds: Float = frame) = step(FloatArray(bands) { level }, noise, seconds)
    private fun AnalyzerMotion.quiet(seconds: Float = frame) = step(null, null, seconds)

    @Test
    fun oldSwitchIsTakenOver() {
        assertEquals(AnalyzerStyle.Bars, AnalyzerStyle.stored(null, true))
        assertEquals(AnalyzerStyle.Off, AnalyzerStyle.stored(null, false))
        assertEquals(AnalyzerStyle.Turbine, AnalyzerStyle.stored("turbine", false))
        assertEquals(AnalyzerStyle.Off, AnalyzerStyle.stored("off", true))
        assertEquals(AnalyzerStyle.Bars, AnalyzerStyle.stored("gibt es nicht", true))
        assertEquals(AnalyzerStyle.Off, AnalyzerStyle.stored("", false))
    }

    @Test
    fun everyStyleShowsSoundAndFadesOutCompletely() {
        val tone = FloatArray(AnalyzerMotion.SAMPLES) { (0.5 * sin(2 * PI * 440 * it / 44_100)).toFloat() }
        for (style in AnalyzerStyle.entries - AnalyzerStyle.Off) {
            val motion = AnalyzerMotion.create(style)!!
            assertNull("$style", motion.next(null, 0, frame))
            repeat(30) { assertNotNull("$style", motion.next(tone, 44_100, frame)) }
            assertNotNull("$style klingt aus", motion.next(null, 0, frame))
            var frames = 0
            while (motion.next(null, 0, frame) != null) assertTrue("$style endet nicht", ++frames < 150)
            assertNull("$style", motion.next(null, 0, frame))
        }
        assertNull(AnalyzerMotion.create(AnalyzerStyle.Off))
    }

    @Test
    fun invalidFloatsDoNotBreakAnyStyle() {
        val invalid = listOf(Float.NaN, Float.POSITIVE_INFINITY, Float.NEGATIVE_INFINITY, Float.MAX_VALUE)
        val buffer = ByteBuffer.allocate(4 * 44_100).order(ByteOrder.LITTLE_ENDIAN)
        repeat(44_100) { buffer.putFloat(if (it % 3 == 0) invalid[it / 3 % invalid.size] else 0.3f * sin(it * 0.05f)) }
        buffer.flip()
        val history = AudioHistory()
        history.append(buffer, 0, SampleFormat.Float32, 1, 44_100)
        val samples = FloatArray(AnalyzerMotion.SAMPLES)
        val rate = history.window(500_000, samples)
        assertEquals(44_100, rate)
        for (style in AnalyzerStyle.entries - AnalyzerStyle.Off) {
            val motion = AnalyzerMotion.create(style)!!
            repeat(10) {
                val values = when (val shown = motion.next(samples, rate, frame)!!) {
                    is AnalyzerFrame.Bars -> shown.levels.toList()
                    is AnalyzerFrame.Blocks -> shown.glow.toList()
                    is AnalyzerFrame.Peaks -> shown.bars.toList() + shown.peaks.toList()
                    is AnalyzerFrame.Sonogram -> listOf(shown.alpha)
                    is AnalyzerFrame.Wave -> shown.points.toList()
                    is AnalyzerFrame.Rainbow -> shown.bands.flatMap { it.toList() }
                }
                assertTrue("$style", values.all { it in -1f..1f })
            }
            // Bliebe ein ungültiger Wert hängen, klänge die Anzeige nie aus.
            var frames = 0
            while (motion.next(null, 0, frame) != null) assertTrue("$style endet nicht", ++frames < 150)
        }
    }

    @Test
    fun blocksFallEvenlyAndGlowAtTheHighestRow() {
        val motion = BlocksMotion(2, 10)
        val top = motion.at(1f, 2) as AnalyzerFrame.Blocks
        assertEquals(10, top.lit[0])
        val later = motion.at(0f, 2, 0.18f) as AnalyzerFrame.Blocks
        assertEquals(8, later.lit[0])
        assertEquals(10, later.ghosts[0])
        assertTrue(later.glow[0] in 0.5f..0.95f)
    }

    @Test
    fun peaksStayAboveTheBarsAndFallFasterAndFaster() {
        val motion = PeaksMotion(false, 1)
        motion.at(1f, 1)
        val heights = List(40) { (motion.at(0f, 1) as AnalyzerFrame.Peaks).also { f -> assertTrue(f.peaks[0] >= f.bars[0]) }.peaks[0] }
        assertTrue(heights[0] > 0.99f)
        assertTrue(heights[30] - heights[31] > heights[0] - heights[1])
    }

    @Test
    fun peakDoesNotFallBelowTheBar() {
        val motion = PeaksMotion(true, 1)
        motion.at(1f, 1)
        var last: AnalyzerFrame.Peaks? = null
        repeat(200) { last = motion.at(0.4f, 1) as AnalyzerFrame.Peaks }
        assertEquals(0.4f, last!!.peaks[0], 1e-4f)
    }

    @Test
    fun sonogramMovesLeftWithTheLowsAtTheBottom() {
        val step = 1 / 30f
        val motion = SonogramMotion(3, 2)
        motion.step(floatArrayOf(1f, 0f), noise, step)
        val shown = motion.step(floatArrayOf(0f, 1f), noise, step) as AnalyzerFrame.Sonogram
        val loud = SonogramMotion.color(1f)
        val silent = SonogramMotion.color(0f)
        // Oben die Höhen: erst still, dann laut; unten die Tiefen umgekehrt.
        assertEquals(listOf(0, silent, loud, 0, loud, silent), shown.pixels.toList())
    }

    @Test
    fun scrollingDoesNotDependOnTheFrameRate() {
        for (rate in listOf(8, 24, 30, 60)) {
            val scroll = Scroll(30f)
            assertEquals("$rate", 60.0, (1..2 * rate).sumOf { scroll.steps(1f / rate) }.toDouble(), 1.0)
        }
    }

    @Test
    fun sonogramColorsStartTransparent() {
        assertEquals(0, SonogramMotion.color(0f) ushr 24)
        assertEquals(0xFF8B2C95.toInt(), SonogramMotion.color(0.25f))
        assertEquals(0xFFFCFFA4.toInt(), SonogramMotion.color(1f))
        assertEquals(255, SonogramMotion.color(0.6f) ushr 24)
    }

    @Test
    fun waveShowsTheMiddleOfTheSamples() {
        val samples = FloatArray(AnalyzerMotion.SAMPLES) { if (it in 1792 until 2304) 0.5f else -1f }
        val wave = WaveMotion().step(null, samples, frame) as AnalyzerFrame.Wave
        assertEquals(256, wave.points.size)
        assertTrue(wave.points.all { it == 0.5f })
    }

    @Test
    fun rainbowSpreadsWithTheVolumeAndRunsToTheLeft() {
        val motion = RainbowMotion(true, 8)
        val first = motion.at(1f, 6, 0.1f) as AnalyzerFrame.Rainbow
        assertTrue(first.bands[0].last() < -0.5f)
        assertTrue(first.bands[5].last() > 0.5f)
        assertTrue(abs(first.bands[2].last()) < abs(first.bands[0].last()))
        val second = motion.at(1f, 6, 0.1f) as AnalyzerFrame.Rainbow
        // Eine Zehntelsekunde sind drei Schritte.
        assertEquals(first.bands[0].last(), second.bands[0][4], 0f)
        assertNotEquals(first.step, (motion.at(1f, 6, 0.1f) as AnalyzerFrame.Rainbow).step)
    }

    @Test
    fun fadedRainbowStartsAgainWithoutTheOldTrail() {
        val motion = RainbowMotion(false, 8)
        repeat(8) { motion.at(1f, 6) }
        while (motion.quiet() != null) Unit
        val again = motion.at(1f, 6) as AnalyzerFrame.Rainbow
        assertEquals(0f, again.bands[0][0], 0f)
    }

    @Test
    fun figuresHaveTheirPixels() {
        for (figure in listOf(PixelFigure.Cat, PixelFigure.Comet)) {
            assertTrue(figure.frames.size > 1)
            assertTrue(figure.frames.all { f -> f.size == figure.width * figure.height && f.any { it != 0 } })
            assertTrue(!figure.frames[0].contentEquals(figure.frames[1]))
        }
    }
}
