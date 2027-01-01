package strawberrytag.android.playback

import androidx.media3.common.MediaItem
import androidx.media3.common.Player
import java.lang.reflect.Proxy
import org.junit.Assert.assertEquals
import org.junit.Test

class PlayCounterTest {
    private var playing = false
    private var loop = false
    private val item = MediaItem.Builder().setMediaId("1").build()
    private val counted = mutableListOf<Long>()
    private val player = Proxy.newProxyInstance(Player::class.java.classLoader, arrayOf(Player::class.java)) { _, method, _ ->
        when (method.name) {
            "addListener" -> null
            "getCurrentMediaItem" -> item
            "isPlaying" -> playing
            else -> error("nicht nachgebildet: ${method.name}")
        }
    } as Player
    private val counter = PlayCounter(player, { counted += it }, loopActive = { loop }, songIdOf = { it.mediaId.toLongOrNull() }).also { it.attach() }

    private fun move(reason: Int, mediaId: String = "1") {
        val position = Player.PositionInfo(null, 0, MediaItem.Builder().setMediaId(mediaId).build(), null, 0, 0, 0, -1, -1)
        counter.onPositionDiscontinuity(position, position, reason)
    }

    private fun pauseAtEnd() = counter.onPlayWhenReadyChanged(false, Player.PLAY_WHEN_READY_CHANGE_REASON_END_OF_MEDIA_ITEM)

    @Test fun countsOnlyWhatPlayedToTheEnd() {
        move(Player.DISCONTINUITY_REASON_AUTO_TRANSITION)
        move(Player.DISCONTINUITY_REASON_SEEK, "2")
        move(Player.DISCONTINUITY_REASON_REMOVE, "3")
        move(Player.DISCONTINUITY_REASON_AUTO_TRANSITION, "server")
        assertEquals(listOf(1L), counted)
    }

    @Test fun countsTheEndOfTheQueueOnce() {
        // Eine geladene, nie gespielte Warteschlange.
        counter.onPlaybackStateChanged(Player.STATE_ENDED)
        assertEquals(emptyList<Long>(), counted)
        counter.onIsPlayingChanged(true)
        counter.onPlaybackStateChanged(Player.STATE_ENDED)
        counter.onPlaybackStateChanged(Player.STATE_ENDED)
        assertEquals(listOf(1L), counted)
    }

    @Test fun countsASleepTimerAtTheEndOnce() {
        pauseAtEnd()
        move(Player.DISCONTINUITY_REASON_AUTO_TRANSITION)
        assertEquals(listOf(1L), counted)
        move(Player.DISCONTINUITY_REASON_AUTO_TRANSITION)
        assertEquals(listOf(1L, 1L), counted)
    }

    @Test fun ignoresALoop() {
        loop = true
        pauseAtEnd()
        move(Player.DISCONTINUITY_REASON_SEEK)
        assertEquals(emptyList<Long>(), counted)
    }
}
