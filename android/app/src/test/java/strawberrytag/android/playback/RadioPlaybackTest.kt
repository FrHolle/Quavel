package strawberrytag.android.playback

import androidx.media3.common.C
import androidx.media3.common.MediaItem
import androidx.media3.common.MediaMetadata
import androidx.media3.common.Metadata
import androidx.media3.common.PlaybackException
import androidx.media3.common.Player
import androidx.media3.datasource.DataSource
import androidx.media3.extractor.metadata.icy.IcyInfo
import java.io.IOException
import java.lang.reflect.Proxy
import java.net.UnknownHostException
import javax.net.ssl.SSLException
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.radio.RadioStation

/** Live-Verhalten mit einem nachgebildeten Player. */
class RadioPlaybackTest {
    private val station = RadioStation("rb-1", "Sender Eins", "https://radio.example/live", RadioStation.Source.BROWSER)
    private fun item(mediaId: String) =
        MediaItem.Builder().setMediaId(mediaId).setMediaMetadata(MediaMetadata.Builder().setTitle("Sender Eins").setStation("Sender Eins").build()).build()

    private var item = item(station.mediaId)
    private var state = Player.STATE_BUFFERING
    private val calls = ArrayList<String>()

    private val player = Proxy.newProxyInstance(Player::class.java.classLoader, arrayOf(Player::class.java)) { _, method, args ->
        when (method.name) {
            "addListener" -> null
            "getCurrentMediaItem" -> item
            "getCurrentMediaItemIndex" -> 0
            "getPlaybackState" -> state
            "getPlayWhenReady", "isPlaying" -> true
            "replaceMediaItem" -> { item = args[1] as MediaItem; null }
            "stop" -> { calls += "stop"; state = Player.STATE_IDLE; null }
            "prepare" -> { calls += "prepare"; state = Player.STATE_BUFFERING; null }
            "seekToDefaultPosition" -> { calls += "live"; null }
            else -> error("nicht nachgebildet: ${method.name}")
        }
    } as Player

    private val started = ArrayList<RadioStation>()
    private val radio = RadioPlayback(player, started::add).also { it.attach() }

    private fun playWhenReady(on: Boolean) = radio.onPlayWhenReadyChanged(on, Player.PLAY_WHEN_READY_CHANGE_REASON_USER_REQUEST)

    @Test fun reconnectsAfterAPauseButNotAtTheStart() {
        playWhenReady(true)
        assertEquals(emptyList<String>(), calls)
        state = Player.STATE_READY
        playWhenReady(false)
        playWhenReady(true)
        assertEquals(listOf("stop", "live", "prepare"), calls)
    }

    @Test fun aRestoredStationConnectsWhenItIsStarted() {
        state = Player.STATE_IDLE
        playWhenReady(true)
        assertEquals(listOf("live", "prepare"), calls)
    }

    @Test fun songsArePausedAsUsual() {
        item = item("42")
        playWhenReady(false)
        playWhenReady(true)
        assertEquals(emptyList<String>(), calls)
    }

    @Test fun eachStartIsReportedOnce() {
        RadioItems.remember(station)
        radio.onMediaItemTransition(item, Player.MEDIA_ITEM_TRANSITION_REASON_PLAYLIST_CHANGED)
        assertFalse(radio.played)
        repeat(3) { radio.onIsPlayingChanged(true); radio.onIsPlayingChanged(false) }
        assertTrue(radio.played)
        assertEquals(listOf(station), started)
    }

    private fun icy(title: String) = radio.onMetadata(Metadata(IcyInfo(ByteArray(0), title, null)))

    @Test fun theTitleOfTheStationIsShownAndTheNameStays() {
        icy("Band - Lied")
        assertEquals("Lied", item.mediaMetadata.title.toString())
        assertEquals("Band", item.mediaMetadata.artist.toString())
        assertEquals("Sender Eins", item.mediaMetadata.station.toString())
        icy("Nachrichten")
        assertEquals("Nachrichten" to "Sender Eins", item.mediaMetadata.title.toString() to item.mediaMetadata.artist.toString())
        icy("")
        assertEquals("Sender Eins", item.mediaMetadata.title.toString())
        assertNull(item.mediaMetadata.artist)
    }

    @Test fun titlesInsideFilesChangeNothing() {
        item = item("42")
        icy("Band - Lied")
        assertEquals("Sender Eins", item.mediaMetadata.title.toString())
    }

    @Test fun problemsGetTheRightMessage() {
        fun problem(code: Int, status: Int? = null, cause: Throwable = IOException(), upgraded: Boolean = false, played: Boolean = false) =
            radioProblem(code, status, listOf(cause), upgraded, played)
        val failed = PlaybackException.ERROR_CODE_IO_NETWORK_CONNECTION_FAILED
        val status = PlaybackException.ERROR_CODE_IO_BAD_HTTP_STATUS
        assertEquals(RadioProblem.NoHttps, problem(failed, cause = SSLException("x")))
        assertEquals(RadioProblem.NoHttps, problem(failed, upgraded = true))
        assertEquals(RadioProblem.NoHttps, problem(status, 302))
        assertEquals(RadioProblem.NoHttps, problem(PlaybackException.ERROR_CODE_IO_CLEARTEXT_NOT_PERMITTED))
        // Ohne Netz liegt es nicht am Sender, und lief er schon, kann er https.
        assertEquals(RadioProblem.Unreachable, problem(failed, cause = UnknownHostException("x"), upgraded = true))
        assertEquals(RadioProblem.Unreachable, problem(failed, cause = SSLException("x"), upgraded = true, played = true))
        assertEquals(RadioProblem.Unreachable, problem(failed))
        assertEquals(RadioProblem.NotFound, problem(status, 404))
        assertEquals(RadioProblem.Refused, problem(status, 403))
        assertEquals(RadioProblem.Format, problem(PlaybackException.ERROR_CODE_PARSING_CONTAINER_UNSUPPORTED))
    }

    @Test fun aRunningStationIsRetriedLonger() {
        assertTrue(mayRetryRadio(played = true, null, secureFailed = true, errorCount = 15))
        assertFalse(mayRetryRadio(played = true, null, secureFailed = false, errorCount = 16))
        assertFalse(mayRetryRadio(played = false, null, secureFailed = true, errorCount = 1))
        assertTrue(mayRetryRadio(played = false, null, secureFailed = false, errorCount = 2))
        assertFalse(mayRetryRadio(played = false, null, secureFailed = false, errorCount = 3))
        assertFalse(mayRetryRadio(played = true, 404, secureFailed = false, errorCount = 1))
        assertTrue(mayRetryRadio(played = true, 503, secureFailed = false, errorCount = 1))
    }

    @Test fun theEndOfTheStreamIsAnInterruption() {
        val ended = Proxy.newProxyInstance(DataSource::class.java.classLoader, arrayOf(DataSource::class.java)) { _, _, _ -> C.RESULT_END_OF_INPUT } as DataSource
        assertThrows(IOException::class.java) { EndlessSource(ended).read(ByteArray(1), 0, 1) }
    }

    @Test fun stationsAreNeverCountedAsListened() = assertNull(PlayedTracker.musicSongId(item))
}
