package strawberrytag.android.data

import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.BuildConfig

class AppChangelogTest {
    private fun read(folder: String) = AppChangelog.parse(File("src/main/res/$folder/changelog.txt").readText())

    @Test
    fun startsWithThisVersion() {
        assertEquals(BuildConfig.VERSION_NAME, read("raw").first().version)
    }

    @Test
    fun languagesMatch() {
        val en = read("raw")
        val de = read("raw-de")
        assertEquals(en.map(::shape), de.map(::shape))
        assertTrue(en.all { change -> change.sections.isNotEmpty() && change.sections.all { it.points.isNotEmpty() } })
        // Kein Abschnitt geht wegen eines Tippfehlers in der Überschrift verloren.
        assertEquals(File("src/main/res/raw/changelog.txt").readLines().count { Regex("""\d+\.\d+\.\d+ .*""").matches(it) }, en.size)
    }

    @Test
    fun ignoresWhatIsNoVersion() {
        val plain = AppChange("1.2.3", "heute", listOf(ChangeSection(null, listOf("a", "b"))))
        assertEquals(listOf(plain), AppChangelog.parse("Vorwort\n\n1.2.3 (heute)\r\n* a\r\n* b\r\n"))
    }

    @Test
    fun readsHeadlineAndSections() {
        val change = AppChange("2.0.0", "heute", listOf(ChangeSection("Neu", listOf("a")), ChangeSection("Behoben", listOf("b"))), "Motto")
        assertEquals(listOf(change), AppChangelog.parse("Motto\n2.0.0 (heute)\nNeu:\n* a\nBehoben:\n* b\n"))
    }

    private fun shape(change: AppChange) = Triple(change.version, change.headline != null, change.sections.map { it.points.size })
}
