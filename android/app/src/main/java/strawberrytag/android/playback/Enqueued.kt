package strawberrytag.android.playback

import strawberrytag.android.R
import strawberrytag.android.UiText

/** Eben eingereihte Titel. An der [id] sind ihre Einträge in der Warteschlange zu erkennen, auch wenn derselbe Titel schon vorher darin stand. */
data class Enqueued(val id: String, val count: Int, val next: Boolean) {
    val message: UiText get() = UiText.Count(if (next) R.plurals.enqueued_next else R.plurals.enqueued_end, count)

    /**
     * Zusammenhängende Bereiche, die „Rückgängig“ aus der Warteschlange entfernt, von hinten nach vorn,
     * damit die vorderen Stellen beim Entfernen gültig bleiben. Der laufende Titel bleibt immer stehen.
     * [queueIds] enthält je Eintrag die Kennung, mit der er eingereiht wurde.
     */
    fun rangesToRemove(queueIds: List<String?>, currentIndex: Int): List<IntRange> {
        val ranges = ArrayList<IntRange>()
        for (i in queueIds.indices.reversed()) {
            if (queueIds[i] != id || i == currentIndex) continue
            val last = ranges.lastOrNull()
            if (last != null && last.first == i + 1) ranges[ranges.lastIndex] = i..last.last else ranges += i..i
        }
        return ranges
    }
}
