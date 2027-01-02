package strawberrytag.android.data

/** Punkte einer Kategorie wie „Neu“; ältere Versionen haben eine einzige ohne Titel. */
data class ChangeSection(val title: String?, val points: List<String>)

/** Änderungen einer Version, neueste zuerst; Quelle ist `res/raw/changelog.txt` in der Sprache der App. */
data class AppChange(val version: String, val date: String, val sections: List<ChangeSection>, val headline: String? = null)

object AppChangelog {
    private val HEAD = Regex("""(\d+\.\d+\.\d+) \((.+)\)""")

    /** Ein Block je Version: wahlweise das Motto, die Versionszeile, dann Punkte, auch unter Kategorien („Neu:“). */
    fun parse(text: String): List<AppChange> = text.replace("\r\n", "\n").trim().split(Regex("\n\\s*\n")).mapNotNull { block ->
        val lines = block.trim().lines().map { it.trim() }
        val head = lines.take(2).indexOfFirst { HEAD.matches(it) }
        if (head < 0) return@mapNotNull null
        val (version, date) = HEAD.matchEntire(lines[head])!!.destructured
        val sections = mutableListOf<Pair<String?, MutableList<String>>>()
        lines.drop(head + 1).filter { it.isNotEmpty() }.forEach { line ->
            if (!line.startsWith("* ") && line.endsWith(":")) {
                sections.add(line.dropLast(1) to mutableListOf())
            } else {
                if (sections.isEmpty()) sections.add(null to mutableListOf())
                sections.last().second.add(line.removePrefix("* "))
            }
        }
        AppChange(version, date, sections.map { ChangeSection(it.first, it.second) }, lines.take(head).firstOrNull())
    }
}
