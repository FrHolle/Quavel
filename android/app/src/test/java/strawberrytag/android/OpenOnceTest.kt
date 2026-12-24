package strawberrytag.android

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class OpenOnceTest {
    @Test fun runsOnceAcrossRecreation() {
        val first = OpenOnce(saved = null, fromHistory = false)
        assertTrue(first.takeStart())
        assertFalse(first.takeStart())
        assertFalse(OpenOnce(first.done, fromHistory = false).takeStart())
    }

    @Test fun waitsForThePermissionAcrossRecreation() {
        val first = OpenOnce(saved = null, fromHistory = false)
        assertTrue(OpenOnce(first.done, fromHistory = false).takeStart())
    }

    @Test fun newerRequestReplacesTheFirst() {
        val open = OpenOnce(saved = null, fromHistory = false)
        open.replaced()
        assertFalse(open.takeStart())
    }

    @Test fun ignoresTheOldIntentFromRecentApps() {
        assertFalse(OpenOnce(saved = null, fromHistory = true).takeStart())
        // Aus den letzten Apps wiederhergestellt, bevor die Berechtigung erteilt war: Der gespeicherte Stand zählt.
        assertTrue(OpenOnce(saved = false, fromHistory = true).takeStart())
    }
}
