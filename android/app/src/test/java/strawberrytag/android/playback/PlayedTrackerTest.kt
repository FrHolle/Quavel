package strawberrytag.android.playback

import androidx.media3.common.MediaItem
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
import org.junit.Assert.assertNull
import org.junit.Test

/** Wann ein Titel als zuletzt gehört gilt, mit einem nachgebildeten Player; „w“ steht für ein Hörwerk. */
class PlayedTrackerTest {
    private val scope = CoroutineScope(Job() + Dispatchers.Default)
    private var item = MediaItem.Builder().setMediaId("1").build()
    private var playing = false
    private var jumping = false

    private val player = Proxy.newProxyInstance(Player::class.java.classLoader, arrayOf(Player::class.java)) { _, method, _ ->
        when (method.name) {
            "addListener", "removeListener" -> null
            "getCurrentMediaItem" -> item
            "isPlaying" -> playing
            else -> error("nicht nachgebildet: ${method.name}")
        }
    } as Player

    private val heard = LinkedBlockingQueue<Long>()
    private val tracker = PlayedTracker(
        player, scope, { heard.add(it) }, loopJumping = { jumping }, listenMs = LISTEN_MS, songIdOf = { it.mediaId.toLongOrNull() },
    ).also { it.attach() }

    @After fun stop() = scope.cancel()

    private fun next(id: String) {
        item = MediaItem.Builder().setMediaId(id).build()
        tracker.onMediaItemTransition(item, Player.MEDIA_ITEM_TRANSITION_REASON_AUTO)
    }

    private fun playing(on: Boolean) {
        playing = on
        tracker.onIsPlayingChanged(on)
    }

    private fun take(): Long? = heard.poll(5, TimeUnit.SECONDS)
    private fun nothing() = assertNull(heard.poll(LISTEN_MS * 2, TimeUnit.MILLISECONDS))

    @Test fun countsAfterAWhileAndAgainAfterAPause() {
        nothing()
        playing(true)
        assertEquals(1L, take())
        nothing()
        playing(false)
        nothing()
        playing(true)
        assertEquals(1L, take())
    }

    @Test fun skippedTracksDoNotCount() {
        playing(true)
        next("2")
        next("3")
        assertEquals(3L, take())
        nothing()
    }

    @Test fun spokenWorksDoNotCount() {
        playing(true)
        next("w")
        nothing()
        next("4")
        assertEquals(4L, take())
    }

    @Test fun loopJumpsNeitherStopNorRestart() {
        playing(true)
        jumping = true
        playing(false)
        playing(true)
        jumping = false
        assertEquals(1L, take())
        jumping = true
        playing(false)
        playing(true)
        nothing()
    }

    private companion object { const val LISTEN_MS = 150L }
}
