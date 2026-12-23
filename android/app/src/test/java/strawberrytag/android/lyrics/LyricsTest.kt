package strawberrytag.android.lyrics

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class LyricsTest {
    private val getJson = """
        {"id":3396226,"trackName":"I Want to Live","artistName":"Borislav Slavov","albumName":"Baldur's Gate 3",
         "duration":233.0,"instrumental":false,
         "plainLyrics":"I feel your breath upon my neck\nThe clock won't stop",
         "syncedLyrics":"[00:17.12] I feel your breath upon my neck\n[00:20.85] The clock won't stop"}
    """.trimIndent()

    @Test fun parseGetReadsAllFields() {
        val m = Lrclib.parseGet(getJson)!!
        assertEquals(3396226L, m.id)
        assertEquals("I Want to Live", m.title)
        assertEquals("Borislav Slavov", m.artist)
        assertEquals("Baldur's Gate 3", m.album)
        assertEquals(233.0, m.durationSec, 0.001)
        assertFalse(m.instrumental)
        assertTrue(m.synced.startsWith("[00:17.12]"))
        assertEquals(m.synced, m.text)
    }

    @Test fun parseGetHandlesNullLyrics() {
        val m = Lrclib.parseGet("""{"id":1,"trackName":"A","artistName":"B","albumName":null,"duration":100,"instrumental":false,"plainLyrics":"la la","syncedLyrics":null}""")!!
        assertEquals("", m.album)
        assertEquals("", m.synced)
        assertEquals("la la", m.text)
    }

    @Test fun parseGetRejectsErrorsAndGarbage() {
        assertNull(Lrclib.parseGet("""{"code":404,"name":"TrackNotFound","message":"Failed to find specified track"}"""))
        assertNull(Lrclib.parseGet("<html>nope</html>"))
        assertNull(Lrclib.parseGet(""))
    }

    @Test fun parseSearchSkipsBadEntries() {
        val list = Lrclib.parseSearch("""[
            {"id":1,"trackName":"A","artistName":"B","duration":200,"plainLyrics":"x","syncedLyrics":null},
            42,
            {"foo":"bar"},
            {"id":2,"trackName":"A","artistName":"B","duration":210,"plainLyrics":null,"syncedLyrics":"[00:01.00]y","instrumental":false}
        ]""")
        assertEquals(listOf(1L, 2L), list.map { it.id })
        assertTrue(Lrclib.parseSearch("{}").isEmpty())
        assertTrue(Lrclib.parseSearch("not json").isEmpty())
    }

    private fun match(id: Long, dur: Double, synced: Boolean = false, plain: Boolean = true) =
        LyricsMatch(id, "T", "A", "", dur, false, if (plain) "p" else "", if (synced) "[00:01.00]s" else "")

    @Test fun bestPrefersSyncedWithinTolerance() {
        val list = listOf(match(1, 200.0), match(2, 203.0, synced = true), match(3, 230.0, synced = true))
        assertEquals(2L, Lrclib.best(list, 200_000)!!.id)
    }

    @Test fun bestPrefersClosestDuration() {
        val list = listOf(match(1, 204.0, synced = true), match(2, 199.5, synced = true))
        assertEquals(2L, Lrclib.best(list, 200_000)!!.id)
    }

    @Test fun bestRejectsOutsideTolerance() {
        val list = listOf(match(1, 194.0, synced = true), match(2, 206.0, synced = true))
        assertNull(Lrclib.best(list, 200_000))
        assertEquals(listOf(1L, 2L), Lrclib.rank(list, 200_000, toleranceSec = 6.0).map { it.id })
    }

    @Test fun bestIgnoresEntriesWithoutText() {
        val empty = LyricsMatch(9, "T", "A", "", 200.0, true, "", "")
        assertNull(Lrclib.best(listOf(empty), 200_000))
        assertEquals(1L, Lrclib.best(listOf(empty, match(1, 201.0)), 200_000)!!.id)
    }

    @Test fun unknownDurationKeepsOrderButSyncedFirst() {
        val list = listOf(match(1, 100.0), match(2, 300.0, synced = true), match(3, 50.0))
        assertEquals(listOf(2L, 1L, 3L), Lrclib.rank(list, 0).map { it.id })
    }

    @Test fun lrcParsesTimestampsAndSorts() {
        val lines = Lrc.parse("[ar:Someone]\n[00:20.85] Zwei\n[00:17.12]Eins\n[01:02.5][01:30.123] Refrain\n[00:25]")
        assertEquals(listOf(17_120L, 20_850L, 25_000L, 62_500L, 90_123L), lines.map { it.timeMs })
        assertEquals(listOf("Eins", "Zwei", "", "Refrain", "Refrain"), lines.map { it.text })
    }

    @Test fun lrcPlainTextKeepsLinesWithoutTimes() {
        val lines = Lrc.parse("\nErste Zeile\n\nZweite Zeile\n")
        assertEquals(listOf("Erste Zeile", "", "Zweite Zeile"), lines.map { it.text })
        assertTrue(lines.all { it.timeMs < 0 })
        assertEquals(-1, Lrc.currentLine(lines, 10_000))
        assertFalse(Lrc.isSynced("Erste Zeile"))
        assertTrue(Lrc.isSynced("[00:01.00] x"))
    }

    @Test fun lrcCurrentLineFollowsPosition() {
        val lines = Lrc.parse("[00:10.00]a\n[00:20.00]b\n[00:30.00]c")
        assertEquals(-1, Lrc.currentLine(lines, 5_000))
        assertEquals(0, Lrc.currentLine(lines, 10_000))
        assertEquals(1, Lrc.currentLine(lines, 29_999))
        assertEquals(2, Lrc.currentLine(lines, 99_000))
        assertTrue(Lrc.parse("   ").isEmpty())
    }
}

class LrcOffsetTest {
    @Test fun offsetMovesLinesEarlierButNotBeforeTheStart() {
        val lines = Lrc.parse("[offset:+500]\n[00:00.20]a\n[00:02.00]b")
        assertEquals(listOf(0L, 1500L), lines.map { it.timeMs })
        assertEquals(3000L, Lrc.parse("[offset:-1000]\n[00:02.00]b").single().timeMs)
    }

    @Test fun onlyTimesAtTheStartOfTheLineCount() {
        val line = Lrc.parse("[1200:05.00] Treffen um [12:30] Uhr").single()
        assertEquals(1200 * 60_000L + 5_000, line.timeMs)
        assertEquals("Treffen um [12:30] Uhr", line.text)
        assertFalse(Lrc.isSynced("Treffen um [12:30] Uhr"))
    }
}

class LyricsTextTest {
    @Test fun removesControlCharactersButKeepsNewlinesAndTabs() {
        assertEquals("a\tb\nc\nd", LyricsText.forTag("\u0000a\tb\r\nc\rd\u0007\u001B "))
        assertEquals("[00:01.00] Zeile", LyricsText.forTag("  [00:01.00] Zeile \n\n"))
    }

    @Test fun limitsLengthAtLineBoundary() {
        val line = "x".repeat(99) + "\n"
        val long = line.repeat(LyricsText.MAX_CHARS / 100 + 50)
        val out = LyricsText.forTag(long)
        assertTrue(out.length <= LyricsText.MAX_CHARS)
        assertTrue(out.endsWith("x"))
        assertEquals(0, out.split("\n").count { it.length != 99 })
    }

    @Test fun limitDoesNotSplitSurrogatePairs() {
        val out = LyricsText.forTag("a" + "😀".repeat(LyricsText.MAX_CHARS))
        assertTrue(out.length <= LyricsText.MAX_CHARS)
        assertFalse(out.last().isHighSurrogate())
    }
}
