package strawberrytag.android.lyrics

import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

/** Dieselben Fälle prüft der Desktop: `tests/data/transcripts.json`. */
class TranscriptTest {
    private fun cases(name: String): List<JSONObject> {
        val file = listOf("../../tests/data/transcripts.json", "../tests/data/transcripts.json").map(::File).first { it.isFile }
        val array = JSONObject(file.readText()).getJSONArray(name)
        assertTrue(array.length() > 0)
        return List(array.length()) { array.getJSONObject(it) }
    }

    @Test fun transcriptsBecomeLrc() {
        for (case in cases("to_lrc")) assertEquals(case.getString("name"), case.getString("lrc"), Transcript.toLrc(case.getString("input")))
    }

    @Test fun lrcBecomesTranscriptsAndText() {
        for (case in cases("from_lrc")) {
            val name = case.getString("name")
            val lrc = case.getString("lrc")
            val length = case.getLong("length_ms")
            assertEquals(name, case.getString("srt"), Transcript.toSrt(lrc, length))
            assertEquals(name, case.getString("vtt"), Transcript.toVtt(lrc, length))
            assertEquals(name, case.getString("text"), Transcript.toText(lrc))
        }
    }

    @Test fun decodesCommonEncodings() {
        assertEquals("Größe", Transcript.decode("Größe".toByteArray()))
        assertEquals("Größe", Transcript.decode("Größe".toByteArray(charset("windows-1252"))))
        assertEquals("Größe", Transcript.decode(byteArrayOf(-1, -2) + "Größe".toByteArray(Charsets.UTF_16LE)))
        assertEquals("Größe", Transcript.decode(byteArrayOf(-2, -1) + "Größe".toByteArray(Charsets.UTF_16BE)))
        assertNull(Transcript.decode(byteArrayOf(1, 0, 2)))
    }

    @Test fun importRejectsUnusableFiles() {
        assertEquals("[00:01.00]Hallo", LyricsFiles.check("1\n00:00:01,000 --> 00:00:02,000\nHallo\n".toByteArray()))
        assertEquals("Nur Text", LyricsFiles.check("Nur Text\n".toByteArray()))
        assertThrows(LyricsFiles.ImportError::class.java) { LyricsFiles.check(ByteArray(0)) }
        assertThrows(LyricsFiles.ImportError::class.java) { LyricsFiles.check(byteArrayOf(0, 1)) }
        assertThrows(LyricsFiles.ImportError::class.java) { LyricsFiles.check(ByteArray(Transcript.MAX_BYTES + 1) { 'a'.code.toByte() }) }
        assertThrows(LyricsFiles.ImportError::class.java) { LyricsFiles.check(ByteArray(LyricsText.MAX_CHARS + 1) { 'a'.code.toByte() }) }
    }

    private fun entry(text: ByteArray, ms: Int, wide: Boolean = false) =
        text + ByteArray(if (wide) 2 else 1) + byteArrayOf((ms shr 24).toByte(), (ms shr 16).toByte(), (ms shr 8).toByte(), ms.toByte())

    @Test fun readsSyncedLyricsFrame() {
        val latin = entry("Größe".toByteArray(Charsets.ISO_8859_1), 1_000) + entry("\nZwei".toByteArray(), 6_000_250)
        assertEquals("[00:01.000]Größe\n[100:00.250]Zwei", SyncedFrame.toLrc(latin, 0))
        val utf16 = entry(byteArrayOf(-1, -2) + "Ā ist".toByteArray(Charsets.UTF_16LE), 1_000, true) + entry("ok".toByteArray(Charsets.UTF_16LE), 2_000, true)
        assertEquals("[00:01.000]Ā ist\n[00:02.000]ok", SyncedFrame.toLrc(utf16, 1))
        assertEquals("", SyncedFrame.toLrc(byteArrayOf(65, 0, 1), 0))
        assertEquals("", SyncedFrame.toLrc(ByteArray(0), 3))
    }

    /** Dauert Minuten oder bricht ab, wenn der Aufwand mit dem Quadrat der Länge wächst. */
    @Test(timeout = 20_000) fun readsLargeLines() {
        val cue = "00:00:01.000 --> 00:00:02.000\n"
        assertEquals("[00:01.00]<v", Transcript.toLrc(cue + "<v" + " ".repeat(1_000_000) + "\n"))
        assertEquals("[00:01.00]Anna: Hallo", Transcript.toLrc("$cue<v   Anna>Hallo\n"))
        val many = "[00:01] ".repeat(100_000)
        assertEquals(100_000, Lrc.parse(many + "Hallo").size)
        assertEquals(true, Lrc.isSynced(many))
        // Viele Zeitmarken vor einem langen Text würden beim Speichern den Arbeitsspeicher füllen.
        assertEquals(0, Lrc.parse(many + "a".repeat(100_000)).size)
        assertEquals("", Transcript.toSrt(many + "a".repeat(100_000), 0))
    }
}
