package strawberrytag.android

import java.io.IOException
import org.junit.Assert.assertEquals
import org.junit.Test

class UiTextTest {
    @Test
    fun ownExceptionsKeepTheirText() {
        assertEquals(UiText.Res(R.string.https_only), TextException(R.string.https_only).uiText())
        assertEquals(UiText.Res(R.string.sync_too_large, "a.age"), TextIOException(R.string.sync_too_large, "a.age").uiText())
    }

    @Test
    fun otherExceptionsShowTheirMessage() {
        assertEquals(UiText.Raw("connection reset"), IOException("connection reset").uiText())
        assertEquals(UiText.Raw("IOException"), IOException().uiText())
    }
}
