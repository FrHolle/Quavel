package strawberrytag.android.tagging

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.data.titleIsFilename
import strawberrytag.android.lyrics.Lrc

/** Gleiche Fälle wie die GTest-Tests der Desktop-Version, damit beide sich gleich verhalten. */
class TagLogicTest {
    @Test fun parsesFilename() {
        val v = TagFormat.parseFilename("%track% - %artist% - %title%", "Music/Album/03 - Band - Song Name.mp3")
        assertEquals(mapOf("track" to "03", "artist" to "Band", "title" to "Song Name"), v)
    }

    @Test fun parsesDirectories() {
        val v = TagFormat.parseFilename("%artist%/%album%/%track% %title%", "Music/Band/Best Of/07 Hit.flac")
        assertEquals("Band", v?.get("artist"))
        assertEquals("Best Of", v?.get("album"))
        assertEquals("07", v?.get("track"))
        assertEquals("Hit", v?.get("title"))
    }

    @Test fun dummySkipsParts() {
        val v = TagFormat.parseFilename("%dummy% - %title%", "x/abc - Title.ogg")
        assertEquals(mapOf("title" to "Title"), v)
    }

    @Test fun noMatchReturnsNull() {
        assertNull(TagFormat.parseFilename("%track% - %title%", "Songname.mp3"))
    }

    @Test fun formatsWithPercentAndUnknown() {
        val values = mapOf("artist" to "A", "title" to "T", "track" to "3")
        val f = TagFormat.format("%artist% - %title% 100%% %unknown%") { values[it] }
        assertEquals("A - T 100% %unknown%", f)
        assertEquals("03 T", TagFormat.format("%track2% %title%") { TagFields.formatValue(it, values) })
        assertEquals("003 T", TagFormat.format("%track3% %title%") { TagFields.formatValue(it, values) })
        assertEquals("0003 T", TagFormat.format("%track4% %title%") { TagFields.formatValue(it, values) })
    }

    @Test fun sanitizesFilenames() {
        assertEquals("AC\u2215DC\uA789 Back\uFF1F", TagFormat.sanitizeFilename("AC/DC: Back?"))
        assertEquals("\u2216\u2217\u2033\u2039\u203A\u2223", TagFormat.sanitizeFilename("\\*\"<>|"))
        assertEquals("..\u2215x", TagFormat.sanitizeFilename("../x"))
        assertEquals("a_b", TagFormat.sanitizeFilename("a\tb"))
        assertEquals("_CON", TagFormat.sanitizeFilename("CON"))
        assertEquals("name", TagFormat.sanitizeFilename("name. . "))
    }

    @Test fun replacesFilenameCharactersAsSelected() {
        val ascii = TagFormat.FilenameCharacters.Ascii
        val underscore = TagFormat.FilenameCharacters.Underscore
        assertEquals("AC-DC - Back", TagFormat.sanitizeFilename("AC/DC: Back?", ascii))
        assertEquals("At 12-30 'Live'", TagFormat.sanitizeFilename("At 12:30 \"Live\"", ascii))
        assertEquals("_CON", TagFormat.sanitizeFilename("CON?", ascii))
        assertEquals("AC_DC_ Back_", TagFormat.sanitizeFilename("AC/DC: Back?", underscore))
        assertEquals(TagFormat.FilenameCharacters.Similar, TagFormat.FilenameCharacters.fromKey(null))
        TagFormat.FilenameCharacters.entries.forEach { assertEquals(it, TagFormat.FilenameCharacters.fromKey(it.key)) }

        val rename = listOf(TagActions.Action(TagActions.Type.Format, TagFields.FILENAME, format = "%title%"))
        val values = mapOf("title" to "Live: Who?", TagFields.FILENAME to "a")
        assertEquals("Live\uA789 Who\uFF1F", TagActions.apply(rename, values)[TagFields.FILENAME])
        assertEquals("Live - Who", TagActions.apply(rename, values, ascii)[TagFields.FILENAME])
    }

    @Test fun changesCase() {
        assertEquals("Don't Stop Me-Now (Live)", TagActions.changeCase("don't stop me-now (live)", TagActions.CaseMode.Title))
        assertEquals("Hello world", TagActions.changeCase("hELLO WORLD", TagActions.CaseMode.Sentence))
    }

    @Test fun appliesActionsInOrder() {
        val actions = listOf(
            TagActions.Action(TagActions.Type.ReplaceRegex, "artist", "\\s+(featuring|feat|ft)\\.?\\s+", " feat. "),
            TagActions.Action(TagActions.Type.Whitespace),
            TagActions.Action(TagActions.Type.ReplaceRegex, "title", "^(\\d+)\\s*-\\s*(.*)$", "\\2 [\\1]"),
        )
        val result = TagActions.apply(actions, mapOf("artist" to "A  ft B", "title" to "01 - Song", "album" to "X"))
        assertEquals("A feat. B", result["artist"])
        assertEquals("Song [01]", result["title"])
        assertTrue("album" !in result)
    }

    @Test fun titleIsFilenameIgnoresCase() {
        assertTrue(titleIsFilename("Ärzte Live", "ÄRZTE live.MP3"))
        assertTrue(titleIsFilename("ärzte live.mp3", "ÄRZTE live.MP3"))
        assertFalse(titleIsFilename("Arzte Live", "ÄRZTE live.MP3"))
    }

    @Test fun parsesLrc() {
        val lines = Lrc.parse("[ar:Band]\n[00:01.50]Eins\n[00:03.00][00:10.00]Refrain\n")
        assertEquals(listOf(1500L, 3000L, 10000L), lines.map { it.timeMs })
        assertEquals(1, Lrc.currentLine(lines, 5000))
    }
}
