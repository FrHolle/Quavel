package strawberrytag.android.tagging

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder

class OpusTagsTest {
    @get:Rule
    val folder = TemporaryFolder()

    private fun resource(path: String) = javaClass.getResourceAsStream(path)!!.use { it.readBytes() }
    private fun audio() = File(folder.root, "tone.opus").apply { writeBytes(resource("/audio/tone.opus")) }
    private fun tags(file: File) = file.inputStream().use { TagReader.read(it.channel, false) }!!

    private class Page(val granule: Long, val sequence: Int, val packetData: List<Byte>, val valid: Boolean)

    private fun pages(data: ByteArray): List<Page> {
        val b = ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN)
        val result = ArrayList<Page>()
        var at = 0
        while (at < data.size) {
            val segments = data[at + 26].toInt() and 0xFF
            val body = at + 27 + segments
            val end = body + (at + 27 until body).sumOf { data[it].toInt() and 0xFF }
            val copy = data.copyOfRange(at, end).also { it.fill(0, 22, 26) }
            // Prüfsumme bitweise, unabhängig von der Tabelle im Code.
            var crc = 0
            for (x in copy) {
                crc = crc xor (x.toInt() shl 24)
                repeat(8) { crc = if (crc < 0) (crc shl 1) xor 0x04C11DB7 else crc shl 1 }
            }
            result += Page(b.getLong(at + 6), b.getInt(at + 18), data.slice(body until end), crc == b.getInt(at + 22))
            at = end
        }
        return result
    }

    /** Alles nach den Tags: Zeitangaben und Ton. */
    private fun sound(file: File) = pages(file.readBytes()).filter { it.granule > 0 }.map { it.granule to it.packetData }

    private fun check(file: File, sound: List<Pair<Long, List<Byte>>>) {
        val pages = pages(file.readBytes())
        assertTrue(pages.all { it.valid })
        assertEquals(pages.indices.toList(), pages.map { it.sequence })
        assertEquals(sound, sound(file))
    }

    @Test fun changesTagsAndKeepsTheRest() {
        val file = audio()
        val sound = sound(file)
        assertTrue(sound.isNotEmpty())
        TagIO.writeFile(file, mapOf("title" to "Größe ♥", "year" to "2023", "track" to "3", "lyrics" to "la\n".repeat(60_000)), CoverChange.Keep)
        check(file, sound)
        val tags = tags(file)
        assertEquals("Größe ♥", tags["title"])
        assertEquals("2023", tags["year"])
        assertEquals("3", tags["track"])
        assertTrue(String(file.readBytes(), Charsets.ISO_8859_1).contains("CUSTOM=bleibt"))

        TagIO.writeFile(file, mapOf("lyrics" to "", "year" to ""), CoverChange.Keep)
        check(file, sound)
        assertNull(tags(file)["lyrics"])
        assertNull(tags(file)["year"])
        assertEquals("Größe ♥", tags(file)["title"])
    }

    @Test fun coverSurvivesOtherChanges() {
        val file = audio()
        val sound = sound(file)
        val gif = resource("/covers/animated.gif")
        TagIO.writeFile(file, emptyMap(), CoverChange.Set(gif, "image/gif"))
        TagIO.writeFile(file, mapOf("artist" to "Jemand"), CoverChange.Keep)
        check(file, sound)
        assertArrayEquals(gif, OpusTags.cover(file)!!.first)
        assertEquals("image/gif", OpusTags.cover(file)!!.second)
        val still = resource("/covers/still.jpg")
        TagIO.writeFile(file, emptyMap(), CoverChange.Set(still, "image/jpeg"))
        assertArrayEquals(still, OpusTags.cover(file)!!.first)
        TagIO.writeFile(file, emptyMap(), CoverChange.Remove)
        check(file, sound)
        assertNull(OpusTags.cover(file))
    }

    /** Paketlängen um die Grenzen von Segmenten und Seiten. */
    @Test fun packetSizesAtTheLimits() {
        val sound = sound(audio())
        for (base in listOf(255, 255 * 255, 2 * 255 * 255)) for (n in maxOf(1, base - 260)..base + 5) {
            if (base > 255 && n % 255 !in setOf(0, 1, 254) && n % 7 != 0) continue
            val file = audio()
            val text = "x".repeat(n)
            TagIO.writeFile(file, mapOf("comment" to text), CoverChange.Keep)
            check(file, sound)
            assertEquals(text, tags(file)["comment"].orEmpty())
        }
    }

    @Test fun damagedFilesStayAsTheyAre() {
        val whole = resource("/audio/tone.opus")
        val file = File(folder.root, "kaputt.opus")
        for (size in listOf(10, 40, 60, 100)) {
            file.writeBytes(whole.copyOf(size))
            assertTrue(runCatching { OpusTags.write(file, mapOf("title" to "x"), CoverChange.Keep) }.isFailure)
            assertArrayEquals(whole.copyOf(size), file.readBytes())
        }
        // Ein abgeschnittenes Ende bleibt erhalten, der Rest ist bearbeitbar.
        file.writeBytes(whole.copyOf(whole.size - 50))
        OpusTags.write(file, mapOf("comment" to "y".repeat(70_000)), CoverChange.Keep)
        assertArrayEquals(whole.copyOfRange(whole.size - 90, whole.size - 50), file.readBytes().takeLast(40).toByteArray())
        assertFalse(OpusTags.isOpus(File(folder.root, "ton.ogg").apply { writeBytes(resource("/audio/tone.ogg")) }))
        assertEquals(1, folder.root.listFiles()!!.count { it.name.startsWith("kaputt") })
    }
}
