package strawberrytag.android.ui

import java.util.Locale
import org.junit.Assert.assertEquals
import org.junit.Test

class FormatSpeedTest {
    @Test
    fun followsTheLanguage() {
        assertEquals("1,25×", formatSpeed(1.25f, Locale.GERMANY))
        assertEquals("1.25×", formatSpeed(1.25f, Locale.ENGLISH))
        assertEquals("0,8×", formatSpeed(0.8f, Locale.GERMANY))
        assertEquals("1×", formatSpeed(1f, Locale.ENGLISH))
    }
}
