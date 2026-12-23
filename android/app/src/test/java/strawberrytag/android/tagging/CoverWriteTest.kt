package strawberrytag.android.tagging

import org.jaudiotagger.audio.AudioFileIO
import org.jaudiotagger.tag.FieldKey
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

/** Animierte Cover bleiben beim Schreiben Byte für Byte erhalten. */
class CoverWriteTest {
    @get:Rule
    val folder = TemporaryFolder()

    private fun resource(path: String) = javaClass.getResourceAsStream(path)!!.use { it.readBytes() }
    private fun cover(name: String) = resource("/covers/$name")
    private fun audio(ext: String): File = File(folder.root, "tone.$ext").apply { writeBytes(resource("/audio/tone.$ext")) }
    private fun embedded(file: File) = AudioFileIO.read(file).tag.firstArtwork

    private val covers = mapOf(
        "animated.gif" to "image/gif", "animated.png" to "image/png",
        "animated.webp" to "image/webp", "animated.avif" to "image/avif",
        "animated.jxl" to "image/jxl",
    )

    @Test
    fun newCoverIsEmbeddedUnchangedAndSurvivesOtherChanges() {
        for (ext in listOf("mp3", "flac", "ogg", "m4a")) for ((name, mime) in covers) {
            // M4A bekommt nur, was es kennt.
            if (ext == "m4a" && CoverChoice(cover(name), mime).lostInM4a) continue
            val file = audio(ext)
            TagIO.writeFile(file, emptyMap(), CoverChange.Set(cover(name), mime))
            assertArrayEquals("$ext $name", cover(name), embedded(file).binaryData)
            assertEquals("$ext $name", mime, embedded(file).mimeType)

            TagIO.writeFile(file, mapOf("title" to "Neuer Titel", "artist" to "Jemand"), CoverChange.Keep)
            assertEquals("Neuer Titel", AudioFileIO.read(file).tag.getFirst(FieldKey.TITLE))
            assertArrayEquals("$ext $name nach Titeländerung", cover(name), embedded(file).binaryData)
            assertEquals("$ext $name nach Titeländerung", mime, embedded(file).mimeType)
        }
    }

    @Test
    fun replacingLeavesOneCover() {
        for (ext in listOf("mp3", "flac", "ogg", "m4a")) {
            val file = audio(ext)
            TagIO.writeFile(file, emptyMap(), CoverChange.Set(cover("animated.gif"), "image/gif"))
            TagIO.writeFile(file, emptyMap(), CoverChange.Set(cover("still.jpg"), "image/jpeg"))
            assertEquals(ext, 1, AudioFileIO.read(file).tag.artworkList.size)
            assertArrayEquals(ext, cover("still.jpg"), embedded(file).binaryData)
            TagIO.writeFile(file, emptyMap(), CoverChange.Remove)
            assertNull(ext, embedded(file))
        }
    }

    @Test
    fun m4aNeverLosesAnAnimationSilently() {
        val webp = CoverChoice(cover("animated.webp"), "image/webp")
        assertTrue(webp.lostInM4a)
        assertEquals(CoverChange.Keep, webp.changeFor(m4a = true))
        val still = cover("still.jpg")
        assertEquals(CoverChange.Set(still, "image/jpeg"), webp.withStill(still).changeFor(m4a = true))
        // Andere Dateien bekommen auch dann die Animation.
        assertEquals(CoverChange.Set(webp.data, "image/webp"), webp.withStill(still).changeFor(m4a = false))

        val gif = CoverChoice(cover("animated.gif"), "image/gif")
        assertFalse(gif.lostInM4a)
        assertEquals(CoverChange.Set(gif.data, "image/gif"), gif.changeFor(m4a = true))
    }

    /** Andere Programme betten in M4A auch WebP ein; auch das bleibt beim Bearbeiten anderer Felder erhalten. */
    @Test
    fun foreignCoverInM4aIsKept() {
        val file = audio("m4a")
        TagIO.writeFile(file, emptyMap(), CoverChange.Set(cover("animated.webp"), "image/webp"))
        TagIO.writeFile(file, mapOf("title" to "Neuer Titel"), CoverChange.Keep)
        assertArrayEquals(cover("animated.webp"), embedded(file).binaryData)
    }

    @Test
    fun recognizesM4aFiles() {
        assertTrue(isM4a("M4A", ""))
        assertTrue(isM4a("m4b", "audio/mpeg"))
        assertTrue(isM4a("", "audio/mp4"))
        assertFalse(isM4a("mp3", "audio/mpeg"))
        assertFalse(isM4a("flac", "audio/flac"))
    }
}
