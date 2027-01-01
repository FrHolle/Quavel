package strawberrytag.android.radio

/** Sendertitel (ICY), meist „Interpret - Titel“. Ohne Trenner ist der ganze Text der Titel. */
data class StreamTitle(val artist: String, val title: String) {
    companion object {
        private const val MAX = 300
        private const val SEPARATOR = " - "

        /** Null, wenn der Sender nichts Brauchbares schickt; dann bleibt nur der Sendername. */
        fun parse(raw: String?): StreamTitle? {
            // Die Leerzeichen am Rand gehören zum Trenner, „ - Titel“ hat keinen Interpreten.
            val padded = " " + oneLine(raw.orEmpty(), MAX) + " "
            val artist = padded.substringBefore(SEPARATOR, "").trim()
            val title = (if (SEPARATOR in padded) padded.substringAfter(SEPARATOR) else padded).trim()
            return when {
                title.any { it.isLetterOrDigit() } -> StreamTitle(artist.takeIf { a -> a.any { it.isLetterOrDigit() } }.orEmpty(), title)
                artist.any { it.isLetterOrDigit() } -> StreamTitle("", artist)
                else -> null
            }
        }
    }
}
