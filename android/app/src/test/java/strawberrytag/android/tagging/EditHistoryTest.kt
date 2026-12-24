package strawberrytag.android.tagging

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class EditHistoryTest {
    private val history = EditHistory<Map<String, String>>()
    private var state = mapOf("album" to "Alt")

    private fun type(field: String, text: String) {
        state = history.type(field, state) { if (text == Multi.KEEP) it else it + (field to text) }
    }

    @Test fun typingIsOneStep() {
        for (t in listOf("N", "Ne", "Neu")) type("album", t)
        assertEquals("Neu", state["album"])
        type("title", "X")
        state = history.undo(state)!!
        assertEquals(mapOf("album" to "Neu"), state)
        state = history.undo(state)!!
        assertEquals(mapOf("album" to "Alt"), state)
        assertFalse(history.canUndo)
        state = history.redo(state)!!
        assertEquals("Neu", state["album"])
        assertTrue(history.canRedo)
        type("album", "Neu!")
        assertFalse(history.canRedo)
    }

    @Test fun typingBackLeavesNoStep() {
        type("album", "Al")
        type("album", "Alt")
        assertFalse(history.canUndo)
        type("album", "Alt2")
        assertTrue(history.canUndo)
    }

    /** Bei mehreren Dateien: Zwischenstände überschreiben die verschiedenen Werte nicht endgültig. */
    @Test fun keepRestoresTheValuesBeforeTyping() {
        type("album", "<kee")
        type("album", Multi.KEEP)
        assertEquals("Alt", state["album"])
        type("album", "Neu")
        assertNull(history.cancelTyping("title"))
        assertEquals(mapOf("album" to "Alt"), history.cancelTyping("album"))
        assertFalse(history.canUndo)
    }

    @Test fun otherChangesEndTheTyping() {
        type("album", "A")
        history.record(state)
        state = state + ("genre" to "Rock")
        type("album", "AB")
        assertEquals("Rock", state["genre"])
        assertEquals("A", history.undo(state)!!["album"])
    }
}
