package strawberrytag.android.playback

import androidx.media3.common.Player
import org.junit.Assert.assertEquals
import org.junit.Test

class RepeatModeTest {
    @Test fun cyclesThroughQueueAndTrack() {
        val modes = generateSequence(Player.REPEAT_MODE_OFF, ::nextRepeatMode).take(4).toList()
        assertEquals(listOf(Player.REPEAT_MODE_OFF, Player.REPEAT_MODE_ALL, Player.REPEAT_MODE_ONE, Player.REPEAT_MODE_OFF), modes)
    }
}
