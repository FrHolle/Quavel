package strawberrytag.android.lyrics

/** Aufbereitung fremder Lyrics, bevor sie in eine Datei geschrieben werden. */
object LyricsText {
    /** Höchstlänge in Zeichen für den Tag. */
    const val MAX_CHARS = 256 * 1024

    /**
     * Zeilenenden vereinheitlichen, Steuerzeichen außer `\n` und `\t` entfernen, Ränder kürzen
     * und auf [MAX_CHARS] begrenzen (an einer Zeilengrenze, wenn möglich).
     */
    fun forTag(text: String): String {
        val clean = clean(text)
        if (clean.length <= MAX_CHARS) return clean
        var cut = clean.substring(0, MAX_CHARS)
        if (cut.last().isHighSurrogate()) cut = cut.dropLast(1)
        val nl = cut.lastIndexOf('\n')
        return (if (nl > MAX_CHARS / 2) cut.substring(0, nl) else cut).trimEnd()
    }

    /** Wie [forTag], aber ohne die Länge zu begrenzen. */
    fun clean(text: String): String {
        val normalized = text.replace("\r\n", "\n").replace('\r', '\n')
        return buildString(normalized.length) {
            for (c in normalized) {
                if (c == '\n' || c == '\t' || !(Character.isISOControl(c) || c == ' ' || c == ' ' || c == '\uFEFF')) append(c)
            }
        }.trim()
    }
}
