package strawberrytag.android.tagging

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.TextException
import java.io.ByteArrayOutputStream
import java.io.File
import java.nio.ByteBuffer
import java.nio.file.Files

class MidiFileTest {
    private fun bytes(vararg parts: Any): ByteArray = ByteArrayOutputStream().apply {
        for (p in parts) when (p) {
            is Int -> write(p)
            is String -> write(p.toByteArray(Charsets.ISO_8859_1))
            is ByteArray -> write(p)
        }
    }.toByteArray()

    private fun be(n: Int) = ByteBuffer.allocate(4).putInt(n).array()
    private fun number(n: Int): ByteArray = if (n < 0x80) bytes(n) else bytes(*(generateSequence(n shr 7) { it shr 7 }.takeWhile { it > 0 }.toList().reversed().map { it and 0x7F or 0x80 }.toTypedArray()), n and 0x7F)
    private fun header(format: Int, tracks: Int, division: Int) = bytes("MThd", be(6), be(format shl 16 or tracks), division shr 8, division and 0xFF)
    private fun track(vararg events: Any) = bytes(*events).let { bytes("MTrk", be(it.size), it) }
    private fun meta(delta: Int, type: Int, value: ByteArray) = bytes(number(delta), 0xFF, type, number(value.size), value)
    private fun meta(type: Int, value: String) = meta(0, type, bytes(value))
    private fun tempo(delta: Int, us: Int) = meta(delta, 0x51, be(us).copyOfRange(1, 4))
    private fun note(length: Int) = bytes(0, 0x90, 0x3C, 0x64, number(length), 0x80, 0x3C, 0)
    private val end = meta(0, 0x2F, ByteArray(0))
    private fun seconds(data: ByteArray) = MidiFile.parse(data)!!.lengthUs / 1_000_000.0

    private val example = bytes(header(1, 2, 480), track(meta(3, "Beispiel"), tempo(0, 500_000), end), track(note(480), note(480), end))

    @Test fun titleAndLength() {
        val info = MidiFile.parse(example)!!
        assertEquals("Beispiel", info.title)
        assertEquals("", info.artist)
        assertEquals(1_000_000L, info.lengthUs)
    }

    /** Tempowechsel der ersten Spur gelten für die längere zweite, deren Name ein Instrument ist. */
    @Test fun tempoChanges() {
        val data = bytes(header(1, 2, 100), track(tempo(0, 1_000_000), tempo(200, 250_000), end), track(meta(3, "Klavier"), note(600), end))
        assertEquals(3.0, seconds(data), 0.0)
        assertEquals("", MidiFile.parse(data)!!.title)
    }

    @Test fun framesAndRunningStatus() {
        assertEquals(2.0, seconds(bytes(header(0, 1, 0xE728), track(tempo(0, 1_000_000), note(2000), end))), 0.0)
        assertEquals(0.0, seconds(bytes(header(0, 1, 0), track(note(480), end))), 0.0)
        val events = bytes(0, 0xC0, 5, 0, 0xF0, 3, 1, 2, 0xF7, 0, 0x90, 0x3C, 0x64, number(960), 0x3C, 0)
        assertEquals(1.0, seconds(bytes(header(0, 1, 480), track(events, end))), 0.0)
    }

    @Test fun karaokeAndEncoding() {
        val info = MidiFile.parse(bytes(header(1, 2, 480), track(meta(3, "Soft Karaoke"), end), track(meta(1, "@LDEUT"), meta(1, "@TDer Titel"), meta(1, "@TDie Band"), end)))!!
        assertEquals("Der Titel", info.title)
        assertEquals("Die Band", info.artist)
        fun title(text: ByteArray) = MidiFile.parse(bytes(header(0, 1, 480), track(meta(0, 3, text), end)))!!.title
        assertEquals("Für Elise", title("Für Elise".toByteArray()))
        assertEquals("Für Elise", title("Für Elise".toByteArray(Charsets.ISO_8859_1)))
        assertEquals("A B", title(bytes(" A", 0, 0x1B, "\nB ")))
        assertEquals(255, title(ByteArray(100_000) { 'x'.code.toByte() }).length)
    }

    /** Beschädigte Dateien lösen keine Ausnahme aus, und die Länge bleibt in den Grenzen. */
    @Test fun damaged() {
        for (size in example.indices) MidiFile.parse(example.copyOf(size))?.let { assertTrue(it.lengthUs <= 1_000_000) }
        for (i in example.indices) for (value in listOf(0, 1, 0x7F, 0x80, 0xF0, 0xF1, 0xFF)) {
            val info = MidiFile.parse(example.copyOf().also { it[i] = value.toByte() }) ?: continue
            assertTrue(info.lengthUs in 0..24L * 60 * 60 * 1_000_000)
            val clean = MidiFile.normalize(example.copyOf().also { it[i] = value.toByte() }) ?: continue
            assertEquals(info.lengthUs.toDouble(), MidiFile.parse(clean)!!.lengthUs.toDouble(), 100.0)
        }
        assertNull(MidiFile.parse(ByteArray(0)))
        assertNull(MidiFile.parse(header(0, 1, 480)))
        assertNull(MidiFile.parse(bytes("MThd", be(-1), ByteArray(6), track(note(480)))))
        // Falsche Größe und Zahl der Spuren.
        assertEquals(0.5, seconds(bytes(header(1, 0xFFFF, 480), "MTrk", be(-1), note(480), end)), 0.0)
        val long = Array(10_000) { meta(0x0FFFFFFF, 6, ByteArray(0)) }
        assertEquals(0.0, seconds(bytes(header(0, 1, 1), track(tempo(0, 0xFFFFFF), *long))), 0.0)
    }

    /** Gleiche Länge, aber eine Spur, ein Tempo und nur gültige Ereignisse. */
    @Test fun normalized() {
        val data = bytes(header(1, 2, 100), track(tempo(0, 1_000_000), tempo(200, 250_000), end), track(number(300), 0x90, 0x3C, 0x64, number(300), 0x3C, 0, end))
        // Der Ton beginnt nach 2,25 Sekunden und dauert 0,75, bei 50 Mikrosekunden je Tick.
        val events = bytes(tempo(0, 500_000), number(45_000), 0x90, 0x3C, 0x64, number(15_000), 0x90, 0x3C, 0, meta(0, 1, ByteArray(0)), end)
        assertArrayEquals(bytes(header(0, 1, 10_000), track(events)), MidiFile.normalize(data))
        // Abgeschnitten und mit einer Pause, die nicht in einen Abstand passt.
        assertEquals(0.5, seconds(MidiFile.normalize(bytes(header(0, 1, 480), "MTrk", be(1000), note(480), 0, 0x90))!!), 0.0)
        assertEquals(20_000.0, seconds(MidiFile.normalize(bytes(header(0, 1, 1), track(note(40_000), end)))!!), 0.0)
        assertNull(MidiFile.normalize(bytes("kein MIDI")))
        assertNull(MidiFile.normalize(bytes(header(0, 1, 480), track(end))))
    }

    /** Die größte Datei mit den kürzesten Ereignissen, auf zwei Spuren: Gleichzeitiges bleibt in der Reihenfolge der Spuren. */
    @Test(timeout = 20_000) fun manyEvents() {
        val count = MidiFile.MAX_SIZE / 4 - 100
        fun events(value: Int) = ByteArray(2 * count) { if (it % 2 == 0) 0 else value.toByte() }
        val data = bytes(header(1, 2, 480), track(0, 0xC0, 1, events(2), number(480), 0xC0, 3, end), track(0, 0xC1, 4, events(5), end))
        assertTrue(data.size <= MidiFile.MAX_SIZE)
        val clean = MidiFile.normalize(data)!!
        assertEquals(0.5, seconds(clean), 0.0)
        val expected = bytes(tempo(0, 500_000), 0, 0xC0, 1, 0, 0xC0, 2)
        assertArrayEquals(expected, clean.copyOfRange(22, 22 + expected.size))
        val second = 22 + tempo(0, 500_000).size + 3 * (count + 1)
        assertArrayEquals(bytes(0, 0xC1, 4, 0, 0xC1, 5), clean.copyOfRange(second, second + 6))
        assertArrayEquals(bytes(number(10_000), 0xC0, 3, meta(0, 1, ByteArray(0)), end), clean.copyOfRange(second + 3 * (count + 1), clean.size))
    }

    @Test fun lengthLimit() {
        fun file(seconds: Int) = bytes(header(0, 1, 1), track(tempo(0, 1_000_000), note(seconds), end))
        assertEquals(86_400.0, seconds(MidiFile.normalize(file(86_400))!!), 0.0)
        assertEquals(0.0, seconds(file(86_401)), 0.0)
        assertNull(MidiFile.normalize(file(86_401)))
    }

    @Test fun readButNeverWritten() {
        val file = File.createTempFile("midi", ".mid")
        try {
            file.writeBytes(example)
            val tags = Files.newByteChannel(file.toPath()).use { TagReader.read(it, mp3 = false) }!!
            assertEquals(mapOf("title" to "Beispiel", TagReader.LENGTH to "1000"), tags)
            assertEquals("Beispiel", TagIO.readFile(file).values["title"])
            assertThrows(TextException::class.java) { TagIO.writeFile(file, mapOf("title" to "Neu"), CoverChange.Keep) }
            assertArrayEquals(example, file.readBytes())
        } finally {
            file.delete()
        }
    }
}
