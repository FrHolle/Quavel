package strawberrytag.android.resume

import org.junit.Assert.assertEquals
import org.junit.Test

class ResumeSpeedTest {
    @Test
    fun keepsNormalSpeeds() {
        assertEquals(1.5f, ResumeTracker.safeSpeed(1.5), 0f)
        assertEquals(1f, ResumeTracker.safeSpeed(null), 0f)
    }

    @Test
    fun clampsInvalidSpeeds() {
        assertEquals(0.25f, ResumeTracker.safeSpeed(0.0), 0f)
        assertEquals(0.25f, ResumeTracker.safeSpeed(-2.0), 0f)
        assertEquals(4f, ResumeTracker.safeSpeed(100.0), 0f)
        assertEquals(1f, ResumeTracker.safeSpeed(Double.NaN), 0f)
        assertEquals(1f, ResumeTracker.safeSpeed(Double.POSITIVE_INFINITY), 0f)
    }
}
