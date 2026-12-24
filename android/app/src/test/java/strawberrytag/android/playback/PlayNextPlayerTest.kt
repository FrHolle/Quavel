package strawberrytag.android.playback

import androidx.media3.exoplayer.source.ShuffleOrder
import org.junit.Assert.assertEquals
import org.junit.Test

class PlayNextPlayerTest {
    private fun ShuffleOrder.toList() = generateSequence(firstIndex.takeIf { it >= 0 }) { i -> getNextIndex(i).takeIf { it >= 0 } }.toList()

    private fun order(vararg indices: Int) = ShuffleOrder.DefaultShuffleOrder(indices, 7)

    @Test fun addedSongsFollowThePlayingOneInTheirOrder() {
        // Titel 1 läuft, die neuen stehen in der Warteschlange dahinter an 2 bis 4; der Zufall würfelt ihre Stelle aus.
        repeat(50) { seed ->
            val inserted = ShuffleOrder.DefaultShuffleOrder(intArrayOf(3, 1, 0, 2), seed.toLong()).cloneAndInsert(2, 3)
            assertEquals(listOf(6, 1, 2, 3, 4, 0, 5), inserted.withNext(1, 2..4).toList())
        }
    }

    @Test fun firstAndLastPosition() {
        assertEquals(listOf(2, 3, 0, 1), order(2, 0, 3, 1).withNext(2, 3..3).toList())
        assertEquals(listOf(2, 0, 1), order(1, 2, 0).withNext(0, 1..1).toList())
    }

    @Test fun laterAddedSongsComeFirst() {
        val once = order(1, 0, 2).cloneAndInsert(1, 1).withNext(0, 1..1)
        val twice = once.cloneAndInsert(1, 1).withNext(0, 1..1)
        assertEquals(listOf(3, 0, 1, 2, 4), twice.toList())
    }

    @Test fun undoRestoresTheOrder() {
        val before = order(3, 1, 0, 2)
        val added = before.cloneAndInsert(2, 3).withNext(1, 2..4)
        val ids = listOf(null, null, "neu", "neu", "neu", null, null)
        val undone = Enqueued("neu", 3, next = true).rangesToRemove(ids, 1).fold(added) { o, r -> o.cloneAndRemove(r.first, r.last + 1) }
        assertEquals(before.toList(), undone.toList())
    }

    @Test fun movingKeepsTheShuffledSongs() {
        val titles = listOf("A", "B", "C", "D", "E")
        val shuffled = order(3, 1, 0, 4, 2)
        for (from in titles.indices) for (to in titles.indices) {
            val moved = titles.toMutableList().apply { add(to, removeAt(from)) }
            assertEquals("DBAEC", shuffled.withMove(from, to).toList().joinToString("") { moved[it] })
        }
    }
}
