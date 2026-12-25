package strawberrytag.android.resume

import androidx.media3.common.MediaItem
import androidx.media3.common.PlaybackParameters
import androidx.media3.common.Player
import java.lang.reflect.Proxy
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.MutableStateFlow
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** Der Tracker mit einem nachgebildeten Player: Rückfrage, vorherige Stelle, kein Zufall bei Hörwerken. */
class ResumeTrackerTest {
    private var now = 1_800_000_000_000L
    private val scope = CoroutineScope(Job() + Dispatchers.Default)

    /** Nur die Teile des Players, die der Tracker benutzt; meldet Änderungen wie ExoPlayer an den Listener. */
    private class FakePlayer {
        var items = listOf<MediaItem>()
        var index = 0
        var position = 0L
        var playing = false
        var shuffle = false
        var speed = 1f
        var state = Player.STATE_READY
        lateinit var listener: Player.Listener

        fun open(newItems: List<MediaItem>, start: Int, pos: Long = 0) {
            items = newItems
            move(start, pos, Player.MEDIA_ITEM_TRANSITION_REASON_PLAYLIST_CHANGED)
        }

        fun move(to: Int, pos: Long, reason: Int = Player.MEDIA_ITEM_TRANSITION_REASON_SEEK) {
            val changed = to != index || reason != Player.MEDIA_ITEM_TRANSITION_REASON_SEEK
            index = to
            position = pos
            if (changed) listener.onMediaItemTransition(items[to], reason)
        }

        fun setPlay(play: Boolean) {
            if (play == playing) return
            playing = play
            listener.onPlayWhenReadyChanged(play, Player.PLAY_WHEN_READY_CHANGE_REASON_USER_REQUEST)
        }

        fun changeShuffle(on: Boolean) {
            if (on == shuffle) return
            shuffle = on
            listener.onShuffleModeEnabledChanged(on)
        }

        fun changeSpeed(to: Float) {
            if (to == speed) return
            speed = to
            listener.onPlaybackParametersChanged(PlaybackParameters(to))
        }

        val player: Player = Proxy.newProxyInstance(Player::class.java.classLoader, arrayOf(Player::class.java)) { _, method, args ->
            when (method.name) {
                "addListener" -> { listener = args[0] as Player.Listener; null }
                "getCurrentMediaItem" -> items.getOrNull(index)
                "getCurrentMediaItemIndex" -> index
                "getMediaItemCount" -> items.size
                "getMediaItemAt" -> items[args[0] as Int]
                "getCurrentPosition" -> position
                "getDuration" -> 1_000_000L
                "getPlayWhenReady", "isPlaying" -> playing
                "getPlaybackState" -> state
                "getShuffleModeEnabled" -> shuffle
                "setShuffleModeEnabled" -> { changeShuffle(args[0] as Boolean); null }
                "hasNextMediaItem" -> index + 1 < items.size
                "seekToNextMediaItem" -> { move(index + 1, 0); null }
                "seekTo" -> { if (args.size == 1) position = args[0] as Long else move(args[0] as Int, args[1] as Long); null }
                "play" -> { setPlay(true); null }
                "pause" -> { setPlay(false); null }
                "setPlaybackSpeed" -> { changeSpeed(args[0] as Float); null }
                "getPlaybackParameters" -> PlaybackParameters(speed)
                "removeListener" -> null
                else -> error("nicht nachgebildet: ${method.name}")
            }
        } as Player
    }

    private fun item(id: String): MediaItem = MediaItem.Builder().setMediaId(id).build()
    private val book = (1..5).map { item("b$it") }
    private val music = (1..3).map { item("m$it") }

    private fun input(item: MediaItem): WorkInput {
        val n = item.mediaId.drop(1).toInt()
        val spoken = item.mediaId.startsWith("b")
        return WorkInput(
            "Titel $n", if (spoken) "Buch" else "Platte", "A", "", if (spoken && n != songInBook) "Hörbuch" else "Rock", n, 1, 1_000_000L, "$n.mp3", "Music",
        )
    }

    private val fake = FakePlayer()
    private val store = ResumeStore(now = { now })
    private val prompt = MutableStateFlow<ResumePrompt?>(null)
    private var ask = true
    private var chosen = false
    private var loopJumping = false
    /** Nummer des Titels im Buch, der ein Lied ist. */
    private var songInBook = 0
    private val tracker = ResumeTracker(fake.player, store, scope, ::input, ask = { ask }, prompt = prompt, now = { now }, takeChosenPosition = { chosen.also { chosen = false } }, loopJumping = { loopJumping }).also { it.attach() }

    private fun remember(chapter: Int, posMs: Long): ResumeRecord {
        val info = WorkResolver().resolve(input(book[0])) { book.map(::input) }!!
        return store.setLocal(ResumeRecord(info.work, info.kind, WorkKey.songKey(input(book[chapter - 1])), posMs), commit = true)
    }

    @After fun stop() = scope.cancel()

    @Test fun asksBeforeContinuing() {
        val saved = remember(4, 500_000)
        fake.open(book, 0)
        assertEquals(3, fake.index)
        assertEquals(497_000L, fake.position)
        // Erst beim Abspielen wird gefragt, und bis zur Antwort spielt nichts.
        assertNull(prompt.value)
        fake.setPlay(true)
        assertNotNull(prompt.value)
        assertFalse(fake.playing)
        // Das Warten ändert die gemerkte Stelle nicht.
        assertEquals(saved, store.get(saved.work))

        now += 2_000
        prompt.value!!.onContinue()
        assertTrue(fake.playing)
        assertNull(prompt.value)
        assertEquals(3, fake.index)
    }

    @Test fun jumpingBackInALoopIsNoPause() {
        ask = false
        val saved = remember(4, 500_000)
        fake.open(book, 3)
        fake.setPlay(true)
        fake.listener.onIsPlayingChanged(true)
        Thread.sleep(1_200)
        now += 5_000
        loopJumping = true
        fake.listener.onIsPlayingChanged(false)
        loopJumping = false
        assertEquals(saved, store.get(saved.work))
        fake.listener.onIsPlayingChanged(true)
        assertEquals(saved, store.get(saved.work))
        // Eine Pause vor dem ersten Ton nach dem Rücksprung wird gespeichert.
        loopJumping = true
        fake.listener.onIsPlayingChanged(false)
        fake.setPlay(false)
        assertEquals(497_000L, store.get(saved.work)!!.posMs)
    }

    @Test fun startsOverAndKeepsThePreviousPosition() {
        val saved = remember(4, 500_000)
        fake.open(book, 0)
        fake.setPlay(true)
        now += 2_000
        prompt.value!!.onRestart()
        assertTrue(fake.playing)
        assertEquals(0, fake.index)
        assertEquals(0L, fake.position)
        assertEquals(saved, store.previous(saved.work))
    }

    @Test fun playAfterOpeningIsNotTheAnswer() {
        remember(1, 500_000)
        fake.open(music, 0)
        fake.setPlay(true)
        // Musik läuft, das Album wird geöffnet: Das zugehörige „Abspielen“ kommt nach der Frage.
        fake.open(book, 0)
        assertNotNull(prompt.value)
        fake.setPlay(true)
        assertFalse(fake.playing)
        assertNotNull(prompt.value)
        now += 2_000
        fake.setPlay(true)
        assertTrue(fake.playing)
        assertNull(prompt.value)
    }

    @Test fun continuesWithoutAsking() {
        ask = false
        remember(2, 500_000)
        fake.open(book, 0)
        fake.setPlay(true)
        assertNull(prompt.value)
        assertTrue(fake.playing)
        assertEquals(1, fake.index)
    }

    @Test fun pickedChapterPlaysAndKeepsThePreviousPosition() {
        val saved = remember(4, 500_000)
        fake.open(book, 1)
        fake.setPlay(true)
        assertNull(prompt.value)
        assertEquals(1, fake.index)
        assertEquals(saved, store.previous(saved.work))
    }

    @Test fun chosenPositionIsNotAsked() {
        val saved = remember(4, 500_000)
        chosen = true
        fake.open(book, 3, 497_000)
        fake.setPlay(true)
        assertNull(prompt.value)
        assertEquals(497_000L, fake.position)
        assertNull(store.previous(saved.work))
        // „Von vorn“ springt nicht zurück zur gemerkten Stelle, merkt sie aber.
        fake.open(music, 0)
        chosen = true
        fake.open(book, 0)
        assertNull(prompt.value)
        assertEquals(0, fake.index)
        assertEquals(saved.track, store.previous(saved.work)!!.track)
    }

    @Test fun speedBelongsToTheWork() {
        songInBook = 2
        val saved = remember(1, 500_000)
        ask = false
        fake.open(book, 0)
        fake.setPlay(true)
        fake.changeSpeed(1.5f)
        assertEquals(1.5, store.get(saved.work)!!.speed, 0.0)
        // Das Lied läuft normal, das Kapitel danach wieder schneller; der Eintrag behält die Geschwindigkeit.
        fake.move(1, 0, Player.MEDIA_ITEM_TRANSITION_REASON_AUTO)
        assertEquals(1f, fake.speed)
        fake.move(2, 0, Player.MEDIA_ITEM_TRANSITION_REASON_AUTO)
        assertEquals(1.5f, fake.speed)
        fake.open(music, 0)
        assertEquals(1f, fake.speed)
        assertEquals(1.5, store.get(saved.work)!!.speed, 0.0)
    }

    @Test fun musicKeepsItsOwnSpeed() {
        val saved = remember(1, 500_000)
        ask = false
        fake.open(music, 0)
        fake.setPlay(true)
        fake.changeSpeed(0.5f)
        fake.move(1, 0, Player.MEDIA_ITEM_TRANSITION_REASON_AUTO)
        assertEquals(0.5f, fake.speed)
        // Das Hörwerk läuft in seiner Geschwindigkeit, danach gilt wieder die der Musik.
        fake.open(book, 0)
        assertEquals(1f, fake.speed)
        fake.changeSpeed(1.5f)
        assertEquals(1.5, store.get(saved.work)!!.speed, 0.0)
        fake.open(music, 0)
        assertEquals(0.5f, fake.speed)
        fake.changeSpeed(1f)
        fake.open(book, 0)
        assertEquals(1.5f, fake.speed)
        fake.open(music, 0)
        assertEquals(1f, fake.speed)
        assertEquals(1.5, store.get(saved.work)!!.speed, 0.0)
    }

    @Test fun songsInABookIgnoreTheSpeedOfMusic() {
        songInBook = 2
        remember(1, 500_000)
        ask = false
        fake.open(music, 0)
        fake.changeSpeed(0.5f)
        fake.open(book, 1)
        assertEquals(1f, fake.speed)
    }

    @Test fun speedOfAFinishedWorkDoesNotStayForMusic() {
        remember(5, 500_000)
        ask = false
        fake.open(book, 4)
        fake.setPlay(true)
        fake.changeSpeed(1.5f)
        fake.state = Player.STATE_ENDED
        fake.listener.onIsPlayingChanged(false)
        fake.changeSpeed(1.25f)
        fake.state = Player.STATE_READY
        fake.open(music, 0)
        assertEquals(1f, fake.speed)
    }

    @Test fun noShuffleInWorks() {
        fake.open(book, 0)
        fake.setPlay(true)
        fake.changeShuffle(true)
        assertFalse(fake.shuffle)
        // Danach gilt „Zufällig“ wieder für Musik.
        fake.open(music, 0)
        assertTrue(fake.shuffle)
    }

    @Test fun shuffledMusicSkipsChapters() {
        fake.changeShuffle(true)
        fake.open(listOf(music[0], book[2], music[1]), 0)
        fake.setPlay(true)
        fake.move(1, 0, Player.MEDIA_ITEM_TRANSITION_REASON_AUTO)
        assertEquals(2, fake.index)
        assertTrue(fake.shuffle)
    }
}
