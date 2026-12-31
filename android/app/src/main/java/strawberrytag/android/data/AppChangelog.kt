package strawberrytag.android.data

/** Änderungen einer Version, neueste zuerst; Quelle ist `res/raw/changelog.txt` in der Sprache der App. */
data class AppChange(val version: String, val date: String, val points: List<String>)

object AppChangelog {
    private val HEAD = Regex("""(\d+\.\d+\.\d+) \((.+)\)""")

    fun parse(text: String): List<AppChange> = text.replace("\r\n", "\n").trim().split(Regex("\n\\s*\n")).mapNotNull { block ->
        val lines = block.trim().lines()
        val (version, date) = HEAD.matchEntire(lines.first().trim())?.destructured ?: return@mapNotNull null
        AppChange(version, date, lines.drop(1).map { it.trim().removePrefix("* ") }.filter { it.isNotEmpty() })
    }
}
