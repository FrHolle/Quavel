package strawberrytag.android.playback

/** Zeile der Warteschlange mit einem Schlüssel, der beim Verschieben gleich bleibt, auch wenn ein Titel mehrfach vorkommt. */
data class QueueRow(val key: Long, val entry: QueueEntry)

/** Zeilen der Warteschlange für die Anzeige. Der Player kennt für seine Einträge keine festen Schlüssel, deshalb werden sie hier vergeben. */
class QueueRows private constructor(val rows: List<QueueRow>, private val nextKey: Long) {
    constructor(queue: List<QueueEntry>) : this(emptyList(), 0L, queue)
    private constructor(old: List<QueueRow>, firstFree: Long, queue: List<QueueEntry>) : this(assign(old, firstFree, queue), firstFree + queue.size)

    fun indexOf(key: Long): Int = rows.indexOfFirst { it.key == key }

    /** Stand des Players übernehmen. Einträge, die es noch gibt, behalten ihren Schlüssel. */
    fun update(queue: List<QueueEntry>) = QueueRows(rows, nextKey, queue)

    fun move(from: Int, to: Int): QueueRows =
        if (from == to) this else QueueRows(rows.toMutableList().apply { add(to, removeAt(from)) }, nextKey)

    fun remove(index: Int) = QueueRows(rows.filterIndexed { i, _ -> i != index }, nextKey)

    fun sameOrder(other: QueueRows): Boolean = rows.size == other.rows.size && rows.indices.all { rows[it].key == other.rows[it].key }

    private companion object {
        fun assign(old: List<QueueRow>, firstFree: Long, queue: List<QueueEntry>): List<QueueRow> {
            if (old.size == queue.size && old.indices.all { old[it].entry.mediaId == queue[it].mediaId }) {
                return queue.mapIndexed { i, e -> QueueRow(old[i].key, e) }
            }
            val keys = old.groupBy({ it.entry.mediaId }, { it.key }).mapValues { ArrayDeque(it.value) }
            return queue.mapIndexed { i, e -> QueueRow(keys[e.mediaId]?.removeFirstOrNull() ?: (firstFree + i), e) }
        }
    }
}

/** Lage einer sichtbaren Zeile in der Liste. */
data class QueueSlot(val index: Int, val offset: Int, val size: Int)

/** Stelle, an die die gezogene Zeile gehört, wenn ihre Oberkante bei [top] steht: die Zeile, über der ihre Mitte liegt. */
fun dropIndex(visible: List<QueueSlot>, dragged: QueueSlot, top: Float): Int {
    val center = top + dragged.size / 2f
    if (visible.isEmpty()) return dragged.index
    return (visible.firstOrNull { center < it.offset + it.size } ?: visible.last()).index
}

/** Rollen am Rand, in Zeilenhöhen pro Sekunde: negativ nach oben, 0 in der Mitte der Liste. */
fun edgeScroll(top: Float, size: Int, start: Int, end: Int): Float {
    if (size <= 0) return 0f
    val above = start + size / 2f - top
    val below = top + size * 1.5f - end
    return when {
        above > 0 && above >= below -> -(above / size * 12).coerceAtMost(15f)
        below > 0 -> (below / size * 12).coerceAtMost(15f)
        else -> 0f
    }
}

/** Aufeinanderfolgende Stellen zusammenfassen, damit sie in einem Schritt zurückkommen. */
fun <T> List<Pair<Int, T>>.runs(): List<Pair<Int, List<T>>> {
    val result = ArrayList<Pair<Int, MutableList<T>>>()
    for ((index, item) in sortedBy { it.first }) {
        val last = result.lastOrNull()
        if (last != null && last.first + last.second.size == index) last.second += item else result += index to mutableListOf(item)
    }
    return result
}
