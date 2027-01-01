package strawberrytag.android.radio

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class StreamTitleTest {
    @Test
    fun splitsAtTheFirstSeparator() {
        assertEquals(StreamTitle("Björk", "Jóga"), StreamTitle.parse("Björk - Jóga"))
        assertEquals(StreamTitle("A", "B - C"), StreamTitle.parse("A - B - C"))
        assertEquals(StreamTitle("", "Nachrichten"), StreamTitle.parse("Nachrichten"))
        assertEquals(StreamTitle("", "Jay-Z live"), StreamTitle.parse("  Jay-Z \n live\u0000"))
    }

    @Test
    fun oneSideMayBeMissing() {
        assertEquals(StreamTitle("", "Titel"), StreamTitle.parse(" - Titel"))
        assertEquals(StreamTitle("", "Interpret"), StreamTitle.parse("Interpret - "))
        for (text in listOf(null, "", "  ", "-", " - ", "- - -")) assertNull(text, StreamTitle.parse(text))
    }

    @Test
    fun longTextsAreCutBetweenCharacters() {
        val title = StreamTitle.parse("a" + "🎵".repeat(400))!!.title
        assertEquals(299, title.length)
        assertTrue(title.last().isLowSurrogate())
    }
}
