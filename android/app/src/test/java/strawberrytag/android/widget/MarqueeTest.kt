package strawberrytag.android.widget

import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.widget.Marquee.Length

class MarqueeTest {
    @Test
    fun shortTitlesStandStill() {
        assertNull(Marquee.lengthFor(60f, 158f))
        assertNull(Marquee.lengthFor(154f, 158f))
        assertEquals(Length.XS, Marquee.lengthFor(155f, 158f))
    }

    @Test
    fun longerTitlesTakeLonger() {
        assertEquals(Length.S, Marquee.lengthFor(300f, 158f))
        assertEquals(Length.M, Marquee.lengthFor(600f, 158f))
        assertEquals(Length.L, Marquee.lengthFor(601f, 158f))
        assertEquals(Length.XL, Marquee.lengthFor(1400f, 158f))
    }

    @Test
    fun extremeTitlesAreCut() {
        assertEquals(Length.XL, Marquee.lengthFor(9000f, 158f))
        assertEquals(Length.XL.maxWidth.toFloat(), Marquee.copyWidth(9000f))
    }

    private fun number(file: String, attribute: String) =
        Regex("""android:$attribute="(\d+)"""").find(File("src/main/res/$file").readText())!!.groupValues[1].toInt()

    @Test
    fun speedStaysReadable() {
        Length.entries.forEachIndexed { i, length ->
            val seconds = number("anim/widget_marquee_${i + 1}.xml", "duration") / 1000f
            assertTrue(length.name, length.maxWidth / seconds in 28f..32f)
        }
    }

    /** Ein Durchlauf reicht: Ein endloses Band ließe den Launcher ständig neu zeichnen. */
    @Test
    fun titleScrollsOnce() {
        for (i in 1..Length.entries.size) {
            val animation = File("src/main/res/anim/widget_marquee_$i.xml").readText()
            assertFalse(animation.contains("repeatCount"))
            // Um genau eine der Kopien, damit das Ende nicht zu sehen ist.
            assertTrue(animation.contains("android:toXDelta=\"-${100 / Marquee.copies.size}%\""))
        }
    }
}
