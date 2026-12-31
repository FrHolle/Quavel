package strawberrytag.android.playback

import androidx.media3.common.PlaybackParameters
import androidx.media3.common.Player
import androidx.media3.common.MediaItem
import androidx.media3.exoplayer.ExoPlayer
import java.lang.reflect.Proxy
import kotlin.coroutines.CoroutineContext
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.MutableStateFlow
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** Die Schleife mit einem nachgebildeten Player: Rücksprung, Titelwechsel, Suchen, zu kurzer Titel. */
class AbLoopPlayerTest {
    /** Führt eingereihte Aufgaben erst mit [runTasks] aus, wie der Hauptthread nach dem laufenden Aufruf. */
    private class Tasks : CoroutineDispatcher() {
        private val tasks = ArrayDeque<Runnable>()
        override fun dispatch(context: CoroutineContext, block: Runnable) { tasks.addLast(block) }
        fun runTasks() { while (true) tasks.removeFirstOrNull()?.run() ?: return }
    }

    private val tasks = Tasks()
    private val scope = CoroutineScope(Job() + tasks)
    private val item = MediaItem.Builder().setMediaId("1").build()
    private var now = 0L
    private var position = 0L
    private var playing = false
    private var state = Player.STATE_READY
    private var pauseAtEnd = false
    private var speed = 1f
    private val seeks = mutableListOf<Long>()
    private lateinit var listener: Player.Listener

    private val player = Proxy.newProxyInstance(ExoPlayer::class.java.classLoader, arrayOf(ExoPlayer::class.java)) { _, method, args ->
        when (method.name) {
            "addListener" -> { listener = args[0] as Player.Listener; null }
            "removeListener" -> null
            "getCurrentMediaItem" -> item
            "isCurrentMediaItemSeekable" -> true
            "getDuration" -> 60_000L
            "getCurrentPosition" -> position
            "getPlaybackState" -> state
            "getPlaybackParameters" -> PlaybackParameters(speed)
            "isPlaying" -> playing && state == Player.STATE_READY
            "getPlayWhenReady" -> playing
            "play" -> { playing = true; null }
            "getPauseAtEndOfMediaItems" -> pauseAtEnd
            "setPauseAtEndOfMediaItems" -> { pauseAtEnd = args[0] as Boolean; null }
            "seekTo" -> { seeks += args[0] as Long; seek(args[0] as Long); null }
            else -> error("nicht nachgebildet: ${method.name}")
        }
    } as ExoPlayer

    private var sleepAtEnd = false
    private val range = MutableStateFlow(AbLoopRange())
    private val loop = AbLoopPlayer(player, scope, range, now = { now }, pauseAtEnd = { sleepAtEnd }).also { it.attach() }

    @Test fun sleepTimerAndLoopShareTheSwitch() {
        sleepAtEnd = true
        loop.refresh()
        assertTrue(pauseAtEnd)
        // Eine Schleife, die entfällt, nimmt den Timer nicht mit.
        playAt(10_000)
        loop.setStart()
        position = 20_000
        loop.setEnd()
        loop.clear()
        assertTrue(pauseAtEnd)
        sleepAtEnd = false
        loop.refresh()
        assertFalse(pauseAtEnd)
    }

    @After fun stop() = scope.cancel()

    private fun info(ms: Long) = Player.PositionInfo(null, 0, item, null, 0, ms, ms, -1, -1)

    private fun seek(ms: Long) {
        val old = position
        position = ms
        listener.onPositionDiscontinuity(info(old), info(ms), Player.DISCONTINUITY_REASON_SEEK)
    }

    private fun playAt(ms: Long) {
        position = ms
        playing = true
        listener.onIsPlayingChanged(true)
        tasks.runTasks()
    }

    private fun setLoop(start: Long, end: Long) {
        position = start
        assertTrue(loop.setStart())
        position = end
        assertTrue(loop.setEnd())
    }

    @Test fun jumpsOnceAtTheEnd() {
        setLoop(10_000, 20_000)
        assertTrue(pauseAtEnd)
        playAt(19_000)
        assertEquals(emptyList<Long>(), seeks)
        playAt(20_000)
        assertEquals(listOf(10_000L), seeks)
        assertTrue(loop.isJumping)
    }

    @Test fun pausedDoesNotJump() {
        setLoop(10_000, 20_000)
        tasks.runTasks()
        assertEquals(emptyList<Long>(), seeks)
    }

    @Test fun anotherTrackRemovesTheLoop() {
        setLoop(10_000, 20_000)
        listener.onMediaItemTransition(item, Player.MEDIA_ITEM_TRANSITION_REASON_AUTO)
        assertEquals(AbLoopRange(), range.value)
        assertFalse(pauseAtEnd)
        playAt(20_000)
        assertEquals(emptyList<Long>(), seeks)
    }

    @Test fun repeatingTheTrackKeepsTheLoop() {
        setLoop(10_000, 20_000)
        seek(30_000)
        assertFalse(pauseAtEnd)
        position = 0
        listener.onMediaItemTransition(item, Player.MEDIA_ITEM_TRANSITION_REASON_REPEAT)
        assertEquals(AbLoopRange(10_000, 20_000), range.value)
        playAt(5_000)
        playAt(20_000)
        assertEquals(listOf(10_000L), seeks)
    }

    @Test fun seekingBehindTheEndPlaysOn() {
        setLoop(10_000, 20_000)
        seek(30_000)
        playAt(30_100)
        assertEquals(emptyList<Long>(), seeks)
        assertEquals(AbLoopRange(10_000, 20_000), range.value)
    }

    private fun endAt(ms: Long) {
        position = ms
        playing = false
        listener.onPlayWhenReadyChanged(false, Player.PLAY_WHEN_READY_CHANGE_REASON_END_OF_MEDIA_ITEM)
    }

    private fun assertRemovedAndPlaying() {
        assertEquals(AbLoopRange(), range.value)
        assertFalse(pauseAtEnd)
        assertFalse(loop.isJumping)
        assertTrue(playing)
    }

    @Test fun trackEndingBeforeTheEndStaysInTheLoop() {
        setLoop(10_000, 20_000)
        endAt(18_000)
        now += 8_000
        endAt(18_000)
        assertEquals(listOf(10_000L, 10_000L), seeks)
        assertEquals(AbLoopRange(10_000, 20_000), range.value)
        assertTrue(playing)
    }

    @Test fun trackEndingRightAfterRestartingRemovesTheLoop() {
        setLoop(10_000, 20_000)
        endAt(18_000)
        now += 499
        endAt(18_000)
        assertEquals(listOf(10_000L), seeks)
        assertRemovedAndPlaying()
    }

    @Test fun theLimitAfterRestartingIsTrackTime() {
        // Bei doppelter Geschwindigkeit sind 250 ms schon eine halbe Sekunde des Titels.
        speed = 2f
        setLoop(10_000, 20_000)
        endAt(10_600)
        now += 250
        endAt(10_600)
        assertEquals(AbLoopRange(10_000, 20_000), range.value)
        now += 249
        endAt(10_600)
        assertRemovedAndPlaying()

        speed = 0.25f
        setLoop(10_000, 20_000)
        now += 60_000
        endAt(10_600)
        now += 2_000
        endAt(10_600)
        assertEquals(AbLoopRange(10_000, 20_000), range.value)
        now += 1_999
        endAt(10_600)
        assertRemovedAndPlaying()
    }

    @Test fun waitsLongerWhenSlowerAndShorterWhenFaster() {
        assertEquals(160L, AbLoopPlayer.waitMs(40, 0.25f))
        assertEquals(200L, AbLoopPlayer.waitMs(100, 0.25f))
        assertEquals(20L, AbLoopPlayer.waitMs(40, 2f))
        // Höchstens 200 ms: Auch bei 2× kommt die Prüfung vor B nie zu spät.
        assertEquals(200L, AbLoopPlayer.waitMs(400, 2f))
        assertEquals(195L, AbLoopPlayer.waitMs(390, 2f))
    }

    @Test fun jumpsAtEverySpeed() {
        for (s in listOf(0.25f, 0.5f, 1f, 2f)) {
            speed = s
            seeks.clear()
            setLoop(10_000, 10_500)
            playAt(10_499)
            assertEquals(emptyList<Long>(), seeks)
            playAt(10_500)
            assertEquals(listOf(10_000L), seeks)
        }
    }

    @Test fun trackEndingAtTheStartRemovesTheLoopEvenAfterLoadingSlowly() {
        setLoop(10_000, 20_000)
        endAt(18_000)
        now += 5_000
        endAt(10_000)
        assertEquals(listOf(10_000L), seeks)
        assertRemovedAndPlaying()
    }

    @Test fun jumpingEndsWhenPlayingAgainOrPaused() {
        setLoop(10_000, 20_000)
        playAt(20_000)
        state = Player.STATE_BUFFERING
        listener.onEvents(player, Player.Events(androidx.media3.common.FlagSet.Builder().build()))
        assertTrue(loop.isJumping)
        state = Player.STATE_READY
        listener.onEvents(player, Player.Events(androidx.media3.common.FlagSet.Builder().build()))
        assertFalse(loop.isJumping)
    }

    @Test fun waitsUntilTheEnd() {
        assertEquals(200L, AbLoopPlayer.waitMs(5_000, 1f))
        assertEquals(50L, AbLoopPlayer.waitMs(100, 2f))
        assertEquals(5L, AbLoopPlayer.waitMs(1, 1f))
        assertEquals(50L, AbLoopPlayer.waitMs(0, 1f))
    }
}
