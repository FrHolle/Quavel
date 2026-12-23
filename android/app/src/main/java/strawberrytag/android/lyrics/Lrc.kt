package strawberrytag.android.lyrics

/** Einfacher LRC-Leser: `[mm:ss.xx] Text`, mehrere Zeitmarken am Zeilenanfang erlaubt, `[offset:…]` wird eingerechnet. */
object Lrc {
    data class Line(val timeMs: Long, val text: String)

    /** Um so viel dürfen Zeilen mit mehreren Zeitmarken den Text höchstens verlängern, wie am Desktop. */
    private const val MAX_EXPANDED_CHARS = 1024 * 1024

    private val tag = Regex("""\[(\d{1,5}):([0-5]?\d)(?:[.:](\d{1,3}))?]""")
    private val offsetTag = Regex("""^\s*\[offset:\s*([+-]?\d{1,9})\s*]\s*$""", RegexOption.IGNORE_CASE)
    private val meta = Regex("""\[\w+:.*]""")

    fun parse(text: String): List<Line> {
        if (text.isBlank()) return emptyList()
        val timed = ArrayList<Line>()
        val plain = ArrayList<Line>()
        var offset = 0L
        var size = 0L
        for (raw in text.lines()) {
            // Einzeln gelesen: Ein Muster für alle zusammen braucht bei sehr vielen Zeitmarken zu viel Stapelspeicher.
            val matches = ArrayList<MatchResult>()
            var start = skipBlank(raw, 0)
            while (true) {
                val m = tag.matchAt(raw, start) ?: break
                matches += m
                start = skipBlank(raw, m.range.last + 1)
            }
            if (matches.isEmpty()) {
                // Kopfzeilen wie [ar:…] oder [length:…] gehören nicht zum Text.
                offsetTag.find(raw)?.let { offset = it.groupValues[1].toLong() }
                if (!raw.trim().matches(meta)) plain += Line(-1, raw.trim())
                continue
            }
            val content = raw.substring(start).trim()
            size += content.length.toLong() * matches.size
            if (size > text.length + MAX_EXPANDED_CHARS) return emptyList()
            for (m in matches) {
                val (mm, ss, frac) = m.destructured
                val fracMs = when (frac.length) { 0 -> 0; 1 -> frac.toInt() * 100; 2 -> frac.toInt() * 10; else -> frac.take(3).toInt() }
                timed += Line(mm.toLong() * 60_000 + ss.toLong() * 1000 + fracMs, content)
            }
        }
        return if (timed.isNotEmpty()) timed.map { it.copy(timeMs = (it.timeMs - offset).coerceAtLeast(0)) }.sortedBy { it.timeMs } else plain.dropWhile { it.text.isEmpty() }.dropLastWhile { it.text.isEmpty() }
    }

    /** true, wenn der Text Zeitmarken enthält. */
    fun isSynced(text: String): Boolean = text.lineSequence().any { tag.matchesAt(it, skipBlank(it, 0)) }

    private fun skipBlank(line: String, from: Int): Int {
        var i = from
        while (i < line.length && (line[i].isWhitespace() || line[i] == '\uFEFF')) i++
        return i
    }

    /** Index der Zeile, die bei [positionMs] läuft; -1 bei reinem Text oder vor der ersten Zeile. */
    fun currentLine(lines: List<Line>, positionMs: Long): Int {
        if (lines.isEmpty() || lines.first().timeMs < 0) return -1
        return lines.indexOfLast { it.timeMs <= positionMs }
    }
}
