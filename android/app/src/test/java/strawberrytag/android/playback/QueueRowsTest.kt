package strawberrytag.android.playback

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class QueueRowsTest {
    private fun queue(ids: String) = ids.mapIndexed { i, c -> QueueEntry(i, c.toString(), c.toString(), "", null) }
    private fun QueueRows.ids() = rows.joinToString("") { it.entry.mediaId }
    private fun QueueRows.keys() = rows.map { it.key }

    @Test fun keysAreUniqueAndSurviveTheMove() {
        val rows = QueueRows(queue("ABAC"))
        assertEquals(4, rows.keys().distinct().size)
        val moved = rows.move(0, 2)
        assertEquals("BAAC", moved.ids())
        assertEquals(listOf(rows.keys()[1], rows.keys()[2], rows.keys()[0], rows.keys()[3]), moved.keys())
        // Der Player meldet danach dieselbe Reihenfolge, auch gleiche Titel behalten ihren Schlüssel.
        assertTrue(moved.update(queue("BAAC")).sameOrder(moved))
        assertEquals("ACBA", rows.move(3, 1).ids().let { QueueRows(queue(it)).ids() })
    }

    @Test fun removedTwinDoesNotTakeTheOtherKey() {
        val rows = QueueRows(queue("AAB"))
        val removed = rows.remove(0)
        assertEquals(rows.keys().drop(1), removed.update(queue("AB")).keys())
    }

    @Test fun restoredEntryGetsAFreshKey() {
        val rows = QueueRows(queue("ABC"))
        val restored = rows.remove(1).update(queue("ABC"))
        assertEquals(rows.keys()[0], restored.keys()[0])
        assertEquals(rows.keys()[2], restored.keys()[2])
        assertFalse(restored.keys()[1] in rows.keys())
    }

    @Test fun changeFromOutsideIsNoticed() {
        val rows = QueueRows(queue("ABC"))
        assertTrue(rows.update(queue("ABC")).sameOrder(rows))
        assertFalse(rows.update(queue("ABCD")).sameOrder(rows))
        assertFalse(rows.update(queue("BAC")).sameOrder(rows))
        assertEquals(0, rows.update(emptyList()).rows.size)
    }

    private val slots = (0..4).map { QueueSlot(it + 10, it * 100, 100) }

    @Test fun dropsWhereTheMiddleIs() {
        val dragged = slots[2]
        assertEquals(12, dropIndex(slots, dragged, 200f))
        assertEquals(12, dropIndex(slots, dragged, 249f))
        assertEquals(13, dropIndex(slots, dragged, 251f))
        assertEquals(11, dropIndex(slots, dragged, 149f))
        assertEquals(10, dropIndex(slots, dragged, -500f))
        assertEquals(14, dropIndex(slots, dragged, 900f))
        assertEquals(12, dropIndex(emptyList(), dragged, 900f))
    }

    @Test fun scrollsOnlyAtTheEdges() {
        assertEquals(0f, edgeScroll(200f, 100, 0, 500), 0f)
        assertTrue(edgeScroll(0f, 100, 0, 500) < 0)
        assertTrue(edgeScroll(400f, 100, 0, 500) > 0)
        assertEquals(-15f, edgeScroll(-900f, 100, 0, 500), 0f)
        assertEquals(15f, edgeScroll(900f, 100, 0, 500), 0f)
    }

    /** Wie [PlayerConnection.restore]: Bereiche von vorn nach hinten einsetzen, hinter dem Ende anhängen. */
    private fun restore(queue: String, removed: List<Pair<Int, Char>>): String {
        val result = queue.toMutableList()
        removed.runs().forEach { (index, items) -> result.addAll(index.coerceAtMost(result.size), items) }
        return result.joinToString("")
    }

    @Test fun undoPutsEntriesBackInPlace() {
        assertEquals("ABC", restore("AC", listOf(1 to 'B')))
        // Alles außer dem laufenden C entfernt, danach wurde X angehängt.
        val others = listOf(0 to 'A', 1 to 'B', 3 to 'D', 4 to 'E')
        assertEquals("ABCDE", restore("C", others))
        assertEquals("ABCDEX", restore("CX", others))
        assertEquals(listOf(0 to listOf('A', 'B'), 3 to listOf('D', 'E')), others.runs())
        assertEquals("AB", restore("A", listOf(5 to 'B')))
    }
}
