package strawberrytag.android.radio

/**
 * Ein Webradio-Sender. [url] ist immer eine https-Adresse aus [StreamAddress].
 * Eigene Adressen können Zugangsschlüssel enthalten, deshalb verrät [toString] sie nicht.
 */
data class RadioStation(
    val id: String,
    val name: String,
    val url: String,
    val source: Source,
    /** Eingetragen war nur http. Klappt die Verbindung nicht, bietet der Sender wahrscheinlich kein https an. */
    val upgraded: Boolean = false,
    /** Nicht jede HLS-Adresse endet auf `.m3u8`. */
    val hls: Boolean = false,
    val homepage: String = "",
    /** Senderbild, nur über https; leer, wenn es keines gibt. */
    val image: String = "",
    val codec: String = "",
    val bitrate: Int = 0,
    val country: String = "",
    val tags: List<String> = emptyList(),
) {
    enum class Source(val key: String) { OWN("own"), BROWSER("browser"), SERVER("server") }

    val mediaId: String get() = MEDIA_PREFIX + id

    override fun toString() = "RadioStation($id)"

    companion object {
        const val MEDIA_PREFIX = "radio:"
        const val MAX_NAME = 200

        fun isRadio(mediaId: String): Boolean = mediaId.startsWith(MEDIA_PREFIX)

        /** Kennung des Senders oder null, wenn die Media-ID zu etwas anderem gehört. */
        fun idOf(mediaId: String): String? = mediaId.takeIf(::isRadio)?.removePrefix(MEDIA_PREFIX)?.ifEmpty { null }

        private val COUNTRY = Regex("[A-Z]{2}")

        /** Zwei Buchstaben oder leer; mit anderem lässt sich kein Land anzeigen. */
        internal fun countryCode(text: String): String = text.uppercase(java.util.Locale.ROOT).takeIf(COUNTRY::matches).orEmpty()

        /** Namen kommen von fremden Servern: einzeilig, ohne Steuerzeichen, begrenzt. */
        internal fun cleanName(name: String): String = oneLine(name, MAX_NAME)
    }
}

/** Was mit einem Sender oder dem Verzeichnis schiefging. Den Text dazu wählt die Oberfläche; die Adresse steht nie dabei. */
class RadioException(val reason: Reason) : java.io.IOException(reason.name) {
    enum class Reason { BAD_ADDRESS, NO_HTTPS, NOT_FOUND, TOO_LARGE, UNREACHABLE, BAD_RESPONSE, NOT_WRITABLE }
}

/** Unsichtbar oder ändert die Richtung der Schrift, ein Name sähe damit anders aus, als er ist. Die Verbinder in Emojis und Schriften bleiben. */
private fun isHidden(c: Char) = c.category == CharCategory.FORMAT && c != '\u200C' && c != '\u200D' && !c.isSurrogate()

/** Eine Zeile ohne Steuerzeichen, höchstens [max] Zeichen, ohne ein Emoji in der Mitte zu teilen. */
internal fun oneLine(text: String, max: Int): String {
    val clean = text.filterNot(::isHidden).map { if (it.isISOControl() || it.isWhitespace()) ' ' else it }.joinToString("").trim().replace(Regex(" {2,}"), " ")
    if (clean.length <= max) return clean
    val end = if (clean[max - 1].isHighSurrogate()) max - 1 else max
    return clean.substring(0, end).trimEnd()
}
