package strawberrytag.android.tagging

import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException
import java.io.OutputStream
import org.junit.Assert.assertEquals
import org.junit.Assert.assertThrows
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class ReplaceContentTest {
    @get:Rule val dir = TemporaryFolder()

    private fun file(name: String, text: String): File = dir.newFile(name).apply { writeText(text) }

    @Test fun writesTheNewContent() {
        val out = ByteArrayOutputStream()
        TagIO.replaceContent(file("neu", "neu"), file("alt", "alt")) { out.apply { reset() } }
        assertEquals("neu", out.toString())
    }

    @Test fun restoresTheOriginalWhenWritingFails() {
        val out = ByteArrayOutputStream()
        var opened = 0
        val error = assertThrows(IOException::class.java) {
            TagIO.replaceContent(file("neu", "neu und länger"), file("alt", "alt")) {
                out.reset()
                if (opened++ > 0) return@replaceContent out
                object : OutputStream() {
                    override fun write(b: Int) = throw IOException("voll")
                    override fun write(b: ByteArray, off: Int, len: Int) {
                        out.write(b, off, 3)
                        throw IOException("voll")
                    }
                }
            }
        }
        assertEquals("voll", error.message)
        assertEquals("alt", out.toString())
    }
}
