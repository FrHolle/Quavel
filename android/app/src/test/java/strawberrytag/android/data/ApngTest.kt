package strawberrytag.android.data

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.ByteArrayInputStream
import javax.imageio.ImageIO

class ApngTest {
    private fun cover(name: String) = javaClass.getResourceAsStream("/covers/$name")!!.use { it.readBytes() }

    @Test
    fun framesAreReadableImages() {
        val apng = Apng.parse(cover("animated.png"))!!
        assertEquals(32 to 32, apng.width to apng.height)
        assertEquals(3, apng.frames.size)
        assertEquals(0, apng.plays)
        for (frame in apng.frames) {
            assertEquals(200, frame.delayMs)
            val image = ImageIO.read(ByteArrayInputStream(apng.png(frame)))
            assertNotNull(image)
            assertEquals(frame.width to frame.height, image.width to image.height)
        }
    }

    @Test
    fun firstFrameEqualsStillImage() {
        val data = cover("animated.png")
        val apng = Apng.parse(data)!!
        val still = ImageIO.read(ByteArrayInputStream(data))
        val first = ImageIO.read(ByteArrayInputStream(apng.png(apng.frames.first())))
        for (y in 0 until 32) for (x in 0 until 32) assertEquals(still.getRGB(x, y), first.getRGB(x, y))
    }

    @Test
    fun stillAndBrokenImagesHaveNoAnimation() {
        assertNull(Apng.parse(cover("still.png")))
        assertNull(Apng.parse(cover("still.jpg")))
        val data = cover("animated.png")
        for (n in data.indices) Apng.parse(data.copyOf(n))
        for (i in data.indices) for (v in listOf(0, 0x7F, 0xFF)) {
            // Was gelesen wird, bleibt immer innerhalb des Bildes.
            val apng = Apng.parse(data.copyOf().also { it[i] = v.toByte() }) ?: continue
            for (f in apng.frames) {
                assertTrue(f.x >= 0 && f.y >= 0 && f.x + f.width <= apng.width && f.y + f.height <= apng.height)
                assertTrue(f.delayMs in 20..60_000)
                apng.png(f)
            }
        }
    }

    @Test
    fun clockKeepsPaceAndSkipsPauses() {
        val clock = FrameClock()
        assertEquals(1100, clock.next(1000, 100))
        // Etwas zu spät begonnen: Der Takt bleibt.
        assertEquals(1200, clock.next(1130, 100))
        // Nach einer Pause geht es von jetzt an weiter, ohne aufzuholen.
        assertEquals(9100, clock.next(9000, 100))
        assertEquals(20, FrameClock.limit(0))
        assertEquals(60_000, FrameClock.limit(Long.MAX_VALUE))
    }

    @Test
    fun orderRepeatsAndEnds() {
        val twice = FrameOrder(3, plays = 2)
        val taken = ArrayList<Int>()
        while (!twice.finished) taken += twice.take()
        assertEquals(listOf(0, 1, 2, 0, 1, 2), taken)

        val endless = FrameOrder(2, plays = 0)
        repeat(100) { assertEquals(it % 2, endless.take()) }
        assertFalse(endless.finished)
    }
}
