package strawberrytag.android.playback

import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class SleepTimerTest {
    private val ends = MutableStateFlow<Long?>(null)
    private var pauses = 0

    @Test fun pausesAtTheEndAndClears() {
        // Jede Abfrage der Uhr ist 20 Sekunden später, so braucht der Test keine Minute.
        var clock = 0L
        runBlocking {
            SleepTimer(this, ends, { pauses++ }, { clock.also { clock += 20_000 } }).start(1)
            assertEquals(60_000L, ends.value)
        }
        assertEquals(1, pauses)
        assertNull(ends.value)
    }

    @Test fun stopAndRestartCancelTheOldTimer() {
        runBlocking {
            val timer = SleepTimer(this, ends, { pauses++ }, { 5_000 })
            timer.start(15)
            timer.start(30)
            assertEquals(1_805_000L, ends.value)
            timer.stop()
        }
        assertEquals(0, pauses)
        assertNull(ends.value)
    }

    @Test fun leftIsRoundedUpToSeconds() {
        assertEquals(900_000L, sleepLeft(900_000, 0))
        assertEquals(900_000L, sleepLeft(900_000, 1))
        assertEquals(899_000L, sleepLeft(900_000, 1_000))
        assertEquals(0L, sleepLeft(5, 10))
        assertNull(sleepLeft(null, 0))
    }
}
