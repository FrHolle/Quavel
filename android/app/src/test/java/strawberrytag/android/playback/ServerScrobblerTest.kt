package strawberrytag.android.playback

import androidx.media3.common.MediaItem
import androidx.media3.common.PlaybackParameters
import androidx.media3.common.Player
import java.lang.reflect.Proxy
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.cancel
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.server.SubsonicException

/** Zählen und Melden gehörter Titel mit einem nachgebildeten Player; IDs mit „s“ sind Titel vom Server. */
class ServerScrobblerTest {
    private val scope = CoroutineScope(Job() + Dispatchers.Default)
    private var item = MediaItem.Builder().setMediaId("m1").build()
    private var playing = false
    private var speed = 1f

    private val player = Proxy.newProxyInstance(Player::class.java.classLoader, arrayOf(Player::class.java)) { _, method, _ ->
        when (method.name) {
            "addListener", "removeListener" -> null
            "getCurrentMediaItem" -> item
            "isPlaying" -> playing
            "getDuration" -> 60_000L
            "getPlaybackParameters" -> PlaybackParameters(speed)
            else -> error("nicht nachgebildet: ${method.name}")
        }
    } as Player

    @Volatile private var result = ServerScrobbler.Delivery.Done
    @Volatile private var counted: Boolean? = false
    private val sent = LinkedBlockingQueue<Pair<String, Boolean>>()
    private val scrobbler = ServerScrobbler(
        player, scope, trackIdOf = { it.mediaId.takeIf { id -> id.startsWith("s") } }, enabled = { true }, account = { "server" },
        report = { id, _, submission -> sent.add(id to submission); if (submission) result else ServerScrobbler.Delivery.Done },
        counted = { _, _ -> counted },
    ).also { it.attach() }

    @After fun stop() = scope.cancel()

    private fun next(id: String) {
        item = MediaItem.Builder().setMediaId(id).build()
        scrobbler.onMediaItemTransition(item, Player.MEDIA_ITEM_TRANSITION_REASON_AUTO)
    }

    private fun play() {
        playing = true
        scrobbler.onIsPlayingChanged(true)
    }

    private fun take() = sent.poll(5, TimeUnit.SECONDS)

    @Test fun countsAfterALocalTrackWithoutAGap() {
        play()
        assertFalse(scrobbler.isCounting)
        next("s1")
        assertTrue(scrobbler.isCounting)
        assertEquals("s1" to false, take())
        next("m2")
        assertFalse(scrobbler.isCounting)
        next("s2")
        assertTrue(scrobbler.isCounting)
    }

    @Test fun pausedDoesNotCount() {
        next("s1")
        assertFalse(scrobbler.isCounting)
        play()
        assertTrue(scrobbler.isCounting)
        playing = false
        scrobbler.onIsPlayingChanged(false)
        assertFalse(scrobbler.isCounting)
    }

    /** Wie viele Sekunden der einminütige Titel laufen muss, bis er als gehört gilt. */
    private fun secondsUntilReported(at: Float): Int {
        speed = at
        next("s1")
        assertEquals("s1" to false, take())
        for (second in 1..1_000) {
            scrobbler.count()
            if (sent.poll(20, TimeUnit.MILLISECONDS) == "s1" to true) return second
        }
        error("nie gemeldet")
    }

    @Test fun halfOfTheTrackCountsAtAnySpeed() {
        assertEquals(15, secondsUntilReported(2f))
        assertEquals(30, secondsUntilReported(1f))
        assertEquals(120, secondsUntilReported(0.25f))
    }

    @Test fun reportsOnceAfterHalfOfTheTrack() {
        next("s1")
        assertEquals("s1" to false, take())
        repeat(29) { scrobbler.count() }
        assertNull(sent.poll(100, TimeUnit.MILLISECONDS))
        repeat(60) { scrobbler.count() }
        assertEquals("s1" to true, take())
        assertNull(sent.poll(100, TimeUnit.MILLISECONDS))
    }

    private fun hear(id: String) {
        next(id)
        assertEquals(id to false, take())
        repeat(30) { scrobbler.count() }
    }

    /** Was nach einem Fehlschlag bei s1 mit dem nächsten Titel gesendet wird. */
    private fun sentAfter(failure: ServerScrobbler.Delivery, known: Boolean?): List<String> {
        result = failure
        hear("s1")
        assertEquals("s1" to true, take())
        // Warten, bis der Fehlschlag verbucht ist.
        Thread.sleep(100)
        result = ServerScrobbler.Delivery.Done
        counted = known
        hear("s2")
        return generateSequence { sent.poll(200, TimeUnit.MILLISECONDS) }.map { it.first }.toList()
    }

    @Test fun repeatsWhatNeverReachedTheServer() = assertEquals(listOf("s1", "s2"), sentAfter(ServerScrobbler.Delivery.NotSent, true))

    @Test fun repeatsAfterALostAnswerOnlyIfNotCounted() = assertEquals(listOf("s1", "s2"), sentAfter(ServerScrobbler.Delivery.Unclear, false))

    @Test fun doesNotCountTwiceAfterALostAnswer() = assertEquals(listOf("s2"), sentAfter(ServerScrobbler.Delivery.Unclear, true))

    @Test fun waitsWhileTheServerCannotBeAsked() = assertEquals(emptyList<String>(), sentAfter(ServerScrobbler.Delivery.Unclear, null))

    @Test fun knowsWhichFailuresAreUnclear() {
        fun after(e: Exception) = ServerScrobbler.deliveryAfter(e)
        assertEquals(ServerScrobbler.Delivery.Unclear, after(java.net.SocketTimeoutException()))
        assertEquals(ServerScrobbler.Delivery.Unclear, after(SubsonicException(0, 504)))
        assertEquals(ServerScrobbler.Delivery.NotSent, after(java.net.UnknownHostException()))
        assertEquals(ServerScrobbler.Delivery.NotSent, after(SubsonicException(0, 40)))
        assertEquals(ServerScrobbler.Delivery.Done, after(SubsonicException(0, 70)))
        assertEquals(ServerScrobbler.Delivery.Done, after(SubsonicException(0, 50)))
        assertEquals(ServerScrobbler.Delivery.NotSent, after(SubsonicException(0, 404)))
        assertTrue(ServerScrobbler.wasCounted(0, 5_000))
        assertTrue(ServerScrobbler.wasCounted(4_000, 5_000))
        assertFalse(ServerScrobbler.wasCounted(1_000, 5_000))
    }
}
