package strawberrytag.android.ui

import org.junit.Assert.assertEquals
import org.junit.Test
import strawberrytag.android.ui.theme.ThemeMode

class ThemeTest {
    @Test fun unknownModesFollowTheSystem() {
        assertEquals(ThemeMode.System, ThemeMode.stored(null))
        assertEquals(ThemeMode.System, ThemeMode.stored("bunt"))
        ThemeMode.entries.forEach { assertEquals(it, ThemeMode.stored(it.key)) }
    }
}
