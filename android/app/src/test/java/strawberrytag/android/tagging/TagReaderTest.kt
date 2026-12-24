package strawberrytag.android.tagging

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test
import java.io.ByteArrayOutputStream
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.file.Files

class TagReaderTest {
    private fun read(data: ByteArray, mp3: Boolean = false): Map<String, String>? {
        val file = File.createTempFile("tags", ".bin")
        try {
            file.writeBytes(data)
            return Files.newByteChannel(file.toPath()).use { TagReader.read(it, mp3) }
        } finally {
            file.delete()
        }
    }

    private fun bytes(vararg parts: Any): ByteArray = ByteArrayOutputStream().apply {
        for (p in parts) when (p) {
            is Int -> write(p)
            is String -> write(p.toByteArray(Charsets.ISO_8859_1))
            is ByteArray -> write(p)
        }
    }.toByteArray()

    private fun be(n: Int) = ByteBuffer.allocate(4).putInt(n).array()
    private fun le(n: Int) = ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN).putInt(n).array()
    private fun safe(n: Int) = byteArrayOf((n shr 21 and 0x7F).toByte(), (n shr 14 and 0x7F).toByte(), (n shr 7 and 0x7F).toByte(), (n and 0x7F).toByte())

    private fun frame(id: String, body: ByteArray, version: Int = 4, plain: Boolean = false) =
        bytes(id, if (version == 4 && !plain) safe(body.size) else be(body.size), 0, 0, body)

    private fun id3(version: Int, vararg frames: ByteArray, flags: Int = 0): ByteArray {
        val body = bytes(*frames)
        return bytes("ID3", version, 0, flags, safe(body.size), body, ByteArray(400))
    }

    @Test fun id3v24() {
        val tags = read(id3(4,
            frame("TIT2", bytes(3, "Käse".toByteArray())), frame("APIC", ByteArray(100_000)),
            frame("TDRC", bytes(0, "2016-05-01")), frame("TRCK", bytes(0, "3/12")), frame("TPE1", bytes(3, "A", 0, "B")),
            frame("TCON", bytes(0, "17", 0, "Eigenes")),
        ), mp3 = true)!!
        assertEquals("Käse", tags["title"])
        assertEquals(2016, TagReader.year(tags["year"]))
        assertEquals(3, TagReader.number(tags["track"]))
        assertEquals("A / B", tags["artist"])
        assertEquals("Rock / Eigenes", tags["genre"])
    }

    @Test fun id3v23WithUtf16() {
        val tags = read(id3(3,
            frame("TIT2", bytes(1, 0xFF, 0xFE, "Titel ♥".toByteArray(Charsets.UTF_16LE)), 3), frame("TYER", bytes(0, "1995"), 3),
            frame("TCON", bytes(0, "(17)Rock"), 3),
        ), mp3 = true)!!
        assertEquals(mapOf("title" to "Titel ♥", "year" to "1995", "genre" to "Rock"), tags)
    }

    @Test fun id3v23Unsynchronised() {
        val frames = frame("TIT2", bytes(1, 0xFF, 0xFE, "Hi".toByteArray(Charsets.UTF_16LE)), 3)
        val stored = frames.flatMap { if (it.toInt() == -1) listOf(it, 0) else listOf(it) }.toByteArray()
        assertEquals("Hi", read(id3(3, stored, flags = 0x80), mp3 = true)!!["title"])
    }

    /** Frame-Größen über 127 Byte, wie sie manche Programme in ID3v2.4 falsch schreiben. */
    @Test fun id3v24WithPlainSizes() {
        val tags = read(id3(4, frame("COMM", ByteArray(300) { 1 }, plain = true), frame("TALB", bytes(0, "Album"), plain = true)), mp3 = true)!!
        assertEquals("Album", tags["album"])
    }

    @Test fun id3v1FillsGaps() {
        val v1 = bytes("TAG", "Alt".padEnd(30, '\u0000'), "Wer".padEnd(30, '\u0000'), ByteArray(30), "1987", ByteArray(28), 0, 7, 17)
        assertEquals(mapOf("title" to "Alt", "artist" to "Wer", "year" to "1987", "track" to "7", "genre" to "Rock"), read(bytes(ByteArray(50), v1), mp3 = true))
        assertEquals("Neu", read(bytes(id3(4, frame("TIT2", bytes(0, "Neu"))), v1), mp3 = true)!!["title"])
    }

    private fun comments(vararg entries: String) =
        bytes(le(4), "test", le(entries.size), *entries.map { e -> e.toByteArray().let { bytes(le(it.size), it) } }.toTypedArray())

    /** Verteilt Pakete auf Ogg-Seiten mit höchstens 255 Segmenten. */
    private fun ogg(vararg packets: ByteArray) = ByteArrayOutputStream().apply {
        for (packet in packets) {
            val lacing = List(packet.size / 255) { 255 } + packet.size % 255
            var at = 0
            for (part in lacing.chunked(255)) {
                val size = part.sum()
                write(bytes("OggS", ByteArray(10), le(1), ByteArray(8), part.size, part.map { it.toByte() }.toByteArray(), packet.copyOfRange(at, at + size)))
                at += size
            }
        }
    }.toByteArray()

    @Test fun opusWithLargeCoverBeforeTheTags() {
        val picture = "METADATA_BLOCK_PICTURE=" + "A".repeat(200_000)
        val tags = read(ogg(bytes("OpusHead", ByteArray(11)), bytes("OpusTags", comments(picture, "date=2023", "TITLE=Größe", "TRACKNUMBER=1", "ARTIST=A", "ARTIST=B", "ALBUMARTIST=C"))))
        assertEquals(mapOf("year" to "2023", "title" to "Größe", "track" to "1", "artist" to "A / B", "albumartist" to "C"), tags)
    }

    @Test fun vorbisAndFlac() {
        assertEquals(mapOf("genre" to "Folk"), read(ogg(bytes(1, "vorbis", ByteArray(23)), bytes(3, "vorbis", comments("GENRE=Folk")))))
        val block = comments("DATE=1999", "DISCNUMBER=2")
        val flac = bytes("fLaC", 0, 0, 0, 34, ByteArray(34), 0x84, 0, 0, block.size, block)
        assertEquals(mapOf("year" to "1999", "disc" to "2"), read(flac))
    }

    private fun atom(name: String, vararg parts: Any) = bytes(*parts).let { bytes(be(it.size + 8), name, it) }
    private fun data(type: Int, value: ByteArray) = atom("data", be(type), be(0), value)

    @Test fun mp4() {
        val ilst = atom("ilst",
            atom("\u00A9nam", data(1, "Lied ä".toByteArray())), atom("\u00A9day", data(1, "2011-01-01".toByteArray())),
            atom("trkn", data(0, byteArrayOf(0, 0, 0, 4, 0, 9, 0, 0))), atom("covr", data(13, ByteArray(50_000))), atom("aART", data(1, "Wer".toByteArray())),
        )
        val file = bytes(atom("ftyp", "M4A ", be(0)), atom("mdat", ByteArray(1000)), atom("moov", atom("udta", atom("meta", be(0), ilst))))
        assertEquals(mapOf("title" to "Lied ä", "year" to "2011-01-01", "track" to "4", "albumartist" to "Wer"), read(file))
    }

    @Test fun unknownAndDamagedFiles() {
        assertNull(read(bytes("RIFF", ByteArray(100))))
        assertNull(read(ByteArray(3)))
        val whole = ogg(bytes("OpusHead", ByteArray(11)), bytes("OpusTags", comments("TITLE=x", "DATE=2000")))
        // Abgeschnitten: Ausnahme statt Endlosschleife oder riesigem Puffer.
        for (size in 12 until whole.size) runCatching { read(whole.copyOf(size)) }
        assertEquals(emptyMap<String, String>(), read(id3(4), mp3 = true))
    }
}
