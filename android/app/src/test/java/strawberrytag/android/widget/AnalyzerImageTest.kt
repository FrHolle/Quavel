package strawberrytag.android.widget

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class AnalyzerImageTest {
    @Test
    fun imageFollowsTheWidget() = assertEquals(400 to 60, AnalyzerImage.size(200f, 30f))

    /** Auch ohne Platz oder mit unsinnigen Angaben des Launchers entsteht ein gültiges Bild. */
    @Test
    fun imageIsNeverEmpty() {
        for (side in listOf(-50f, 0f, 3f)) {
            val (width, height) = AnalyzerImage.size(side, side)
            assertTrue(width > 0 && height > 0)
        }
    }

    /** Jedes Bild geht an den Launcher, auch große Widgets dürfen nicht beliebig viel verschicken. */
    @Test
    fun imageStaysSmall() {
        val (width, height) = AnalyzerImage.size(2000f, 2000f)
        assertTrue(width * height * 4 < 1_200_000)
    }
}
