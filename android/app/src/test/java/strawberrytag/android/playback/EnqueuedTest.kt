package strawberrytag.android.playback

import org.junit.Assert.assertEquals
import org.junit.Test
import strawberrytag.android.R
import strawberrytag.android.UiText

class EnqueuedTest {
    private data class Entry(val title: String, val id: String? = null)

    private val enqueued = Enqueued("neu", 2, next = true)
    private val a = Entry("A")
    private val b = Entry("B")
    private val c = Entry("C")
    private val newA = Entry("A", "neu")
    private val newX = Entry("X", "neu")

    /** Entfernt wie der Player Bereich für Bereich. */
    private fun undo(queue: List<Entry>, current: Int): List<Entry> {
        val result = queue.toMutableList()
        enqueued.rangesToRemove(queue.map { it.id }, current).forEach { r -> repeat(r.count()) { result.removeAt(r.first) } }
        return result
    }

    @Test fun removesOnlyTheNewEntryOfTheSameSong() {
        assertEquals(listOf(a, b, c), undo(listOf(a, newA, newX, b, c), 0))
        assertEquals(listOf(a, b), undo(listOf(a, b, newA, newX), 0))
    }

    @Test fun findsMovedEntries() {
        assertEquals(listOf(a, b, c), undo(listOf(newX, a, b, newA, c), 1))
    }

    @Test fun shortenedQueue() {
        assertEquals(listOf(b), undo(listOf(b, newX), 0))
        assertEquals(listOf(b, c), undo(listOf(b, c), 0))
        assertEquals(emptyList<Entry>(), undo(emptyList(), -1))
    }

    @Test fun keepsThePlayingEntry() {
        assertEquals(listOf(a, newA, b), undo(listOf(a, newA, newX, b), 1))
        assertEquals(listOf(a, newX, b), undo(listOf(a, newA, newX, b), 2))
        assertEquals(listOf(a, b), undo(listOf(a, newA, newX, b), 3))
    }

    @Test fun keepsEntriesEnqueuedAtAnotherTime() {
        val other = Entry("X", "früher")
        assertEquals(listOf(a, other, b), undo(listOf(a, newA, other, newX, b), 0))
    }

    @Test fun joinsNeighboursFromTheEnd() {
        assertEquals(listOf(4..4, 1..2), enqueued.rangesToRemove(listOf(null, "neu", "neu", null, "neu"), 0))
    }

    @Test fun messages() {
        assertEquals(UiText.Count(R.plurals.enqueued_next, 3), Enqueued("x", 3, next = true).message)
        assertEquals(UiText.Count(R.plurals.enqueued_end, 1), Enqueued("x", 1, next = false).message)
    }
}
