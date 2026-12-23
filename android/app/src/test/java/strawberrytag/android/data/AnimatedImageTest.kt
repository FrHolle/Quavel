package strawberrytag.android.data

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.data.AnimatedImage.Format

class AnimatedImageTest {
    private fun cover(name: String) = javaClass.getResourceAsStream("/covers/$name")!!.use { it.readBytes() }

    @Test
    fun detectsAnimations() {
        assertEquals(Format.Gif, AnimatedImage.detect(cover("animated.gif")))
        assertEquals(Format.Png, AnimatedImage.detect(cover("animated.png")))
        assertEquals(Format.WebP, AnimatedImage.detect(cover("animated.webp")))
        assertEquals(Format.Avif, AnimatedImage.detect(cover("animated.avif")))
        assertEquals(Format.Jxl, AnimatedImage.detect(cover("animated.jxl")))
        assertEquals(Format.Jxl, AnimatedImage.detect(cover("animated-container.jxl")))
    }

    @Test
    fun stillImagesAreNotAnimated() {
        for (name in listOf("still.gif", "still.png", "still.webp", "still.avif", "still.jpg", "still.jxl", "still-container.jxl")) {
            assertNull(name, AnimatedImage.detect(cover(name)))
        }
    }

    @Test
    fun onlyGifAndPngAreKeptInM4a() {
        assertTrue(AnimatedImage.lostInM4a(cover("animated.webp")))
        assertTrue(AnimatedImage.lostInM4a(cover("animated.avif")))
        assertTrue(AnimatedImage.lostInM4a(cover("animated.jxl")))
        assertFalse(AnimatedImage.lostInM4a(cover("animated.gif")))
        assertFalse(AnimatedImage.lostInM4a(cover("animated.png")))
        assertFalse(AnimatedImage.lostInM4a(cover("still.jpg")))
    }

    @Test
    fun brokenDataNeverThrows() {
        assertNull(AnimatedImage.detect(ByteArray(0)))
        for (name in listOf("animated.gif", "animated.png", "animated.webp", "animated.avif", "animated.jxl", "animated-container.jxl")) {
            val data = cover(name)
            // Jede Länge abschneiden und jedes Byte des Kopfes auf Extremwerte setzen.
            for (n in 0 until minOf(data.size, 2000)) AnimatedImage.detect(data.copyOf(n))
            for (i in 0 until minOf(data.size, 400)) for (v in listOf(0, 0x7F, 0x80, 0xFF)) {
                AnimatedImage.detect(data.copyOf().also { it[i] = v.toByte() })
            }
        }
        assertNull(AnimatedImage.detect(cover("animated.gif").copyOf(40)))
    }

    @Test
    fun recognizesStillJxlAndAvif() {
        assertTrue(AnimatedImage.isJxl(cover("still.jxl")))
        assertTrue(AnimatedImage.isJxl(cover("still-container.jxl")))
        assertTrue(AnimatedImage.isAvif(cover("still.avif")))
        assertFalse(AnimatedImage.isAvif(cover("still.webp")))
        assertFalse(AnimatedImage.isJxl(cover("still.jpg")))
    }

    @Test
    fun limitsSizeAndBytes() {
        assertTrue(AnimatedImage.playable(2048, 2048, 1000))
        assertFalse(AnimatedImage.playable(2049, 2048, 1000))
        assertFalse(AnimatedImage.playable(65536, 65536, 1000))
        assertFalse(AnimatedImage.playable(0, 100, 1000))
        assertTrue(AnimatedImage.playable(100, 100, ImageData.MAX_BYTES))
        assertFalse(AnimatedImage.playable(100, 100, ImageData.MAX_BYTES + 1))
    }

    @Test
    fun targetSizeOnlyShrinks() {
        assertEquals(500 to 300, AnimatedImage.targetSize(500, 300, 1024))
        assertEquals(1024 to 512, AnimatedImage.targetSize(2048, 1024, 1024))
        assertEquals(1 to 1024, AnimatedImage.targetSize(1, 4096, 1024))
    }
}
