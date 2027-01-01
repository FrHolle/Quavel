package strawberrytag.android.tv

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class FlamesTest {
    /** Mittlere Höhe der sichtbaren Flammen in den Spalten, als Anteil der Bildhöhe. */
    private fun height(flames: Flames, levels: FloatArray?, part: ClosedFloatingPointRange<Float>): Float {
        var sum = 0
        repeat(30) {
            val pixels = flames.next(levels, 1 / 30f)
            for (i in pixels.indices) if (i % flames.columns / flames.columns.toFloat() in part && pixels[i] ushr 24 > 60) sum++
        }
        return sum / 30f / (flames.columns * flames.rows * (part.endInclusive - part.start))
    }

    @Test
    fun flamesFollowTheLoudness() {
        val flames = Flames()
        val heights = listOf(null, FloatArray(24) { 0.3f }, FloatArray(24) { 0.9f }).map { height(flames, it, 0.2f..0.8f) }
        assertTrue("$heights", heights[0] > 0f && heights[0] < 0.15f)
        assertTrue("$heights", heights[1] > heights[0] * 1.5f && heights[2] > heights[1] * 1.8f)
    }

    @Test
    fun bassBurnsOnTheLeft() {
        val bass = FloatArray(24) { if (it < 8) 0.9f else 0f }
        assertTrue(height(Flames(), bass, 0.05f..0.25f) > 3 * height(Flames(), bass, 0.6f..0.9f))
    }

    @Test
    fun flamesFadeOutToTheSides() {
        val flames = Flames()
        repeat(60) {
            val pixels = flames.next(FloatArray(24) { 1f }, 1 / 30f)
            for (row in 0 until flames.rows) for (x in listOf(0, flames.columns - 1)) {
                assertTrue("Zeile $row, Spalte $x", pixels[row * flames.columns + x] ushr 24 < 40)
            }
        }
    }

    @Test
    fun oddLevelsAndLongRunsAreHarmless() {
        val flames = Flames()
        flames.next(floatArrayOf(), 0.03f)
        flames.next(floatArrayOf(5f), 0.03f)
        repeat(50) { flames.next(FloatArray(24) { 1f }, 7f) }
        assertEquals(flames.columns * flames.rows, flames.next(null, 0f).size)
        assertTrue(flames.glow in 0f..1f)
    }
}
