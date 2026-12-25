package strawberrytag.android.playback

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class AbLoopTest {
    private val loop = AbLoop()
    private val duration = 60_000L

    private fun set(start: Long, end: Long) {
        loop.setStart(start)
        assertTrue(loop.setEnd(end, duration))
    }

    private fun assertRange(start: Long?, end: Long?) {
        assertEquals(start, loop.startMs)
        assertEquals(end, loop.endMs)
    }

    @Test fun jumpsAtTheEnd() {
        set(10_000, 20_000)
        assertFalse(loop.shouldJump(10_000))
        assertFalse(loop.shouldJump(19_999))
        assertTrue(loop.shouldJump(20_000))
    }

    @Test fun onlyAStartDoesNotJump() {
        loop.setStart(10_000)
        assertFalse(loop.isActive)
        assertFalse(loop.shouldJump(50_000))
    }

    @Test fun endWithoutStartBeginsAtTheTrackStart() {
        assertTrue(loop.setEnd(5_000, duration))
        assertRange(0, 5_000)
    }

    @Test fun endBeforeStartSwaps() {
        set(20_000, 10_000)
        assertRange(10_000, 20_000)
    }

    @Test fun newStartBehindTheEndRemovesTheEnd() {
        set(10_000, 20_000)
        loop.setStart(30_000)
        assertRange(30_000, null)
        assertFalse(loop.isActive)
    }

    @Test fun newStartTooCloseToTheEndRemovesTheEnd() {
        set(10_000, 20_000)
        loop.setStart(19_500)
        assertRange(19_500, 20_000)
        loop.setStart(19_501)
        assertRange(19_501, null)
    }

    @Test fun tooShortChangesNothing() {
        loop.setStart(10_000)
        assertFalse(loop.setEnd(10_499, duration))
        assertRange(10_000, null)
        assertTrue(loop.setEnd(10_500, duration))
        assertFalse(loop.setEnd(9_800, duration))
        assertRange(10_000, 10_500)
    }

    @Test fun endKeepsItsDistanceToTheTrackEnd() {
        set(10_000, duration)
        assertRange(10_000, 59_750)
        loop.clear()
        loop.setStart(59_500)
        assertFalse(loop.setEnd(duration, duration))
        assertRange(59_500, null)
    }

    @Test fun seekingBehindTheEndLeavesTheLoopUntilSeekingBack() {
        set(10_000, 20_000)
        loop.seeked(30_000)
        assertFalse(loop.isActive)
        assertFalse(loop.shouldJump(30_000))
        assertRange(10_000, 20_000)
        // Auch vor A läuft es bis B und springt dann.
        loop.seeked(5_000)
        assertTrue(loop.isActive)
        assertFalse(loop.shouldJump(5_000))
        assertTrue(loop.shouldJump(20_010))
    }

    @Test fun oldPositionsDoNotJumpTwice() {
        set(10_000, 20_000)
        assertTrue(loop.shouldJump(20_000))
        assertFalse(loop.shouldJump(20_020))
        assertFalse(loop.shouldJump(20_040))
        assertFalse(loop.shouldJump(10_010))
        assertTrue(loop.shouldJump(20_000))
    }

    @Test fun oldPositionsAfterSeekingBackDoNotJump() {
        set(10_000, 20_000)
        loop.seeked(30_000)
        loop.seeked(15_000)
        assertFalse(loop.shouldJump(30_010))
        assertFalse(loop.shouldJump(15_010))
        assertTrue(loop.shouldJump(20_000))
    }

    @Test fun aLostJumpIsRepeated() {
        set(10_000, 20_000)
        assertTrue(loop.shouldJump(20_000))
        repeat(AbLoop.MAX_SEEKING_POSITIONS) { assertFalse(loop.shouldJump(20_000)) }
        assertTrue(loop.shouldJump(20_000))
    }

    @Test fun clearRemovesBoth() {
        set(10_000, 20_000)
        loop.clear()
        assertNull(loop.startMs)
        assertFalse(loop.shouldJump(20_000))
    }
}
