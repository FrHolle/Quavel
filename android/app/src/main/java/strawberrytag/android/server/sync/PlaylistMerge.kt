package strawberrytag.android.server.sync

/** Änderungen an Playlists vom Server; nur Titel-IDs, ein Titel darf mehrfach vorkommen. Rechnet nur. */
object PlaylistMerge {
    /** Das wievielte Vorkommen eines Titels, damit gleiche Titel unterscheidbar bleiben. */
    private data class Entry(val id: String, val nth: Int)

    private fun entries(ids: List<String>): List<Entry> {
        val counts = HashMap<String, Int>()
        return ids.map { id -> Entry(id, counts.merge(id, 1, Int::plus)!!) }
    }

    /**
     * Wendet die eigenen Änderungen von [base] zu [mine] auf den jetzigen Stand [theirs] an. Zugänge und Entfernungen
     * beider Seiten bleiben; haben beide umsortiert, gilt die eigene Reihenfolge.
     */
    fun merge(base: List<String>, mine: List<String>, theirs: List<String>): List<String> {
        if (theirs == base) return mine
        if (mine == base || mine == theirs) return theirs
        val b = entries(base)
        val m = entries(mine)
        val t = entries(theirs)
        val inBase = b.toHashSet()
        val inMine = m.toHashSet()
        val inTheirs = t.toHashSet()
        val moved = m.filter { it in inBase } != b.filter { it in inMine }
        val (order, other, inOther) = if (moved) Triple(m, t, inTheirs) else Triple(t, m, inMine)
        // Was die andere Seite entfernt hat, fällt weg; was sie hinzugefügt hat, kommt hinter seinen Vorgänger.
        val result = order.filterTo(ArrayList()) { it in inOther || it !in inBase }
        val present = result.toHashSet()
        other.forEachIndexed { i, entry ->
            if (entry in inBase || !present.add(entry)) return@forEachIndexed
            val before = (i - 1 downTo 0).firstOrNull { other[it] in present }
            result.add(if (before == null) 0 else result.indexOf(other[before]) + 1, entry)
        }
        return result.map { it.id }
    }

    /**
     * Ob das Ersetzen einer langen Playlist unterbrochen wurde: Die neuen Titel stehen schon hinter den alten, zum Teil
     * oder ganz. Ohne diese Prüfung gälten sie als fremde Zugänge und kämen bei jedem Versuch noch einmal dazu.
     */
    fun isInterruptedReplace(base: List<String>, mine: List<String>, current: List<String>, packet: Int): Boolean {
        if (mine.size <= packet || base.isEmpty()) return false
        val added = current.size - base.size
        if (added in packet..mine.size && current.subList(0, base.size) == base && current.subList(base.size, current.size) == mine.subList(0, added)) return true
        val left = current.size - mine.size
        return left in 1..base.size && current.subList(left, current.size) == mine && current.subList(0, left) == base.subList(0, left)
    }

    sealed interface Change {
        data object None : Change
        /** Absteigend, damit die übrigen Stellen beim Entfernen in Paketen gültig bleiben. */
        data class Remove(val indices: List<Int>) : Change
        data class Append(val ids: List<String>) : Change
        data class Replace(val ids: List<String>) : Change
    }

    /** Der kleinste Eingriff. Hinzufügen und Entfernen ersetzen die Liste nicht, das schont gleichzeitige Änderungen. */
    fun change(current: List<String>, target: List<String>): Change {
        if (current == target) return Change.None
        if (target.size > current.size && target.subList(0, current.size) == current) return Change.Append(target.drop(current.size))
        var next = 0
        val removed = current.indices.filter { i -> if (next < target.size && current[i] == target[next]) { next++; false } else true }
        return if (next == target.size) Change.Remove(removed.reversed()) else Change.Replace(target)
    }
}
