package strawberrytag.android.auto

import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.radio.RadioStation

/** Reiter „Radio“ mit den Favoriten. Er braucht weder die Bibliothek noch den Zugriff auf Musik. */
object AutoRadio {
    val tab = AutoEntry(AutoId.RADIO, UiText.Res(R.string.radio_title), icon = R.drawable.auto_radio, grid = true)

    /** Die Reiter; „Radio“ nur, wenn es Favoriten gibt. */
    fun tabs(favorites: List<RadioStation>): List<AutoEntry> = if (favorites.isEmpty()) AutoTree.tabs else AutoTree.tabs + tab

    fun entries(favorites: List<RadioStation>): List<AutoEntry> = favorites.take(AutoTree.LIMIT).map(::entry)

    fun entry(station: RadioStation) = AutoEntry(
        AutoId.of(AutoId.STATION, station.id), UiText.Raw(station.name), UiText.Raw(station.tags.take(2).joinToString(" · ")),
        playable = true, station = station.id.takeIf { station.image.isNotEmpty() }, icon = R.drawable.auto_radio,
    )

    /** Der Favorit zu einer Kennung aus dem Menü, sonst null. */
    fun find(favorites: List<RadioStation>, id: String): RadioStation? {
        val parts = AutoId.parts(id)
        return if (parts.size == 2 && parts[0] == AutoId.STATION) favorites.firstOrNull { it.id == parts[1] } else null
    }

    /** Passende Favoriten mit Rang, beste zuerst, siehe [AutoSearch.rank]. */
    fun search(favorites: List<RadioStation>, query: String): List<Pair<RadioStation, Int>> {
        val words = AutoSearch.words(query)
        if (words.isEmpty()) return emptyList()
        return favorites.map { it to AutoSearch.rank(words, it.name, "") }.filter { it.second > 0 }.sortedByDescending { it.second }
    }

    /** Heißt ein Favorit genau so, geht er der Bibliothek vor. */
    const val EXACT = 5
}
