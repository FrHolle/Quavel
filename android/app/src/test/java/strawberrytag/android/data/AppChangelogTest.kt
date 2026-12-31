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
        assertEquals(en.map { it.version to it.points.size }, de.map { it.version to it.points.size })
        assertTrue(en.all { it.points.isNotEmpty() })
        // Kein Abschnitt geht wegen eines Tippfehlers in der Überschrift verloren.
        assertEquals(File("src/main/res/raw/changelog.txt").readLines().count { it.isNotBlank() && !it.startsWith("* ") }, en.size)
    }

    @Test
    fun ignoresWhatIsNoVersion() {
        assertEquals(listOf(AppChange("1.2.3", "heute", listOf("a", "b"))), AppChangelog.parse("Vorwort\n\n1.2.3 (heute)\r\n* a\r\n* b\r\n"))
    }
}
