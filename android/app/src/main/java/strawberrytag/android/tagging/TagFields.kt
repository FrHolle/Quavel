package strawberrytag.android.tagging

import strawberrytag.android.R
import strawberrytag.android.UiText

/** Die bearbeitbaren Felder mit denselben Namen wie in den Formatstrings des Desktop-Quavel. */
object TagFields {
    const val FILENAME = "filename"

    val editable = listOf(
        "title", "artist", "album", "albumartist", "track", "disc", "year", "genre",
        "composer", "performer", "grouping", "comment", "lyrics", FILENAME,
    )

    /** Felder, auf die Aktionen ohne Feldangabe wirken. */
    val text = listOf("title", "artist", "album", "albumartist", "genre", "composer", "performer", "grouping", "comment")

    /** Felder im Editor (Dateiname und Lyrics haben eigene Bereiche). */
    val form = listOf("title", "artist", "album", "albumartist", "track", "disc", "year", "genre", "composer", "performer", "grouping", "comment")

    val numeric = setOf("track", "disc", "year")

    fun label(field: String): UiText = when (field) {
        "title" -> UiText.Res(R.string.field_title)
        "artist" -> UiText.Res(R.string.field_artist)
        "album" -> UiText.Res(R.string.field_album)
        "albumartist" -> UiText.Res(R.string.field_albumartist)
        "track" -> UiText.Res(R.string.field_track)
        "disc" -> UiText.Res(R.string.field_disc)
        "year" -> UiText.Res(R.string.field_year)
        "genre" -> UiText.Res(R.string.field_genre)
        "composer" -> UiText.Res(R.string.field_composer)
        "performer" -> UiText.Res(R.string.field_performer)
        "grouping" -> UiText.Res(R.string.field_grouping)
        "comment" -> UiText.Res(R.string.field_comment)
        "lyrics" -> UiText.Res(R.string.field_lyrics)
        FILENAME -> UiText.Res(R.string.field_filename)
        else -> UiText.Raw(field)
    }

    /** Zusätzliche Platzhalter für Formatstrings, z. B. `%track2%` zweistellig, `%track4%` vierstellig. */
    fun formatValue(field: String, values: Map<String, String>): String? = when (field) {
        "track2" -> padded(values["track"], 2)
        "track3" -> padded(values["track"], 3)
        "track4" -> padded(values["track"], 4)
        "disc2" -> padded(values["disc"], 2)
        else -> values[field]
    }

    private fun padded(value: String?, digits: Int): String? =
        value?.toIntOrNull()?.let { "%0${digits}d".format(it) } ?: value
}

/** Werte für die Platzhalter beim Mehrfachbearbeiten. */
object Multi {
    const val KEEP = "<keep>"
    const val BLANK = "<blank>"
}
