package strawberrytag.android.playback

import androidx.annotation.OptIn
import androidx.media3.common.MediaItem
import androidx.media3.common.PlaybackParameters
import androidx.media3.common.Player
import androidx.media3.common.util.UnstableApi
import androidx.media3.exoplayer.ExoPlayer
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch

/** Gesetzte Schleife für die Oberfläche; null solange nicht gesetzt. */
data class AbLoopRange(val startMs: Long? = null, val endMs: Long? = null)

/**
 * Führt die A-B-Schleife im [PlaybackService] aus, damit sie auch bei ausgeschaltetem Bildschirm läuft.
 * Sie gilt nur für den laufenden Titel und wird nirgends gespeichert. Alles auf dem Thread des Players aufrufen.
 */
@OptIn(UnstableApi::class)
class AbLoopPlayer(
    private val player: ExoPlayer,
    private val scope: CoroutineScope,
    private val range: MutableStateFlow<AbLoopRange> = MutableStateFlow(AbLoopRange()),
    private val now: () -> Long = { System.nanoTime() / 1_000_000 },
    /** Soll auch ohne Schleife am Ende des Titels angehalten werden? Der Player kennt dafür nur einen Schalter. */
    private val pauseAtEnd: () -> Boolean = { false },
) : Player.Listener {
    private val loop = AbLoop()
    private var job: Job? = null

    /** Letzter Neustart, weil der Titel vor B endete. */
    private var restartedAtMs: Long? = null

    /**
     * Vom Rücksprung, bis der Ton wieder läuft. ExoPlayer meldet dazwischen kurz „spielt nicht“; das ist keine Pause.
     * Als letzter Listener anmelden: Zurückgesetzt wird erst, nachdem die anderen das Weiterspielen gesehen haben.
     */
    var isJumping = false
        private set

    val isActive: Boolean get() = loop.isActive

    /** Nach einer Änderung von [pauseAtEnd]. */
    fun refresh() = update()

    fun attach() = player.addListener(this)

    fun detach() {
        player.removeListener(this)
        loop.clear()
        update()
    }

    fun setStart(): Boolean {
        if (!canLoop()) return false
        loop.setStart(player.currentPosition)
        update()
        return true
    }

    /** False, wenn die Schleife zu kurz wäre oder sich im Titel nicht springen lässt. */
    fun setEnd(): Boolean {
        if (!canLoop() || !loop.setEnd(player.currentPosition, player.duration)) return false
        update()
        return true
    }

    fun clear() {
        loop.clear()
        update()
    }

    private fun canLoop() = player.currentMediaItem != null && player.isCurrentMediaItemSeekable && player.duration > 0 &&
        (player.playbackState == Player.STATE_READY || player.playbackState == Player.STATE_BUFFERING)

    override fun onMediaItemTransition(mediaItem: MediaItem?, reason: Int) {
        if (reason == Player.MEDIA_ITEM_TRANSITION_REASON_REPEAT) loop.seeked(player.currentPosition) else loop.clear()
        update()
    }

    override fun onPositionDiscontinuity(oldPosition: Player.PositionInfo, newPosition: Player.PositionInfo, reason: Int) {
        if (reason != Player.DISCONTINUITY_REASON_SEEK || oldPosition.mediaItemIndex != newPosition.mediaItemIndex) return
        loop.seeked(newPosition.positionMs)
        update()
    }

    override fun onIsPlayingChanged(isPlaying: Boolean) = update()

    /** Die laufende Wartezeit gilt noch für die alte Geschwindigkeit. */
    override fun onPlaybackParametersChanged(playbackParameters: PlaybackParameters) = update()

    /**
     * Der Titel war kürzer als angegeben und endete vor B: trotzdem in der Schleife bleiben. Endet er gleich wieder, liegt
     * auch A am oder hinter dem wirklichen Ende. Dann entfällt die Schleife, sonst ginge das ohne Ton endlos weiter.
     */
    override fun onPlayWhenReadyChanged(playWhenReady: Boolean, reason: Int) {
        if (playWhenReady || reason != Player.PLAY_WHEN_READY_CHANGE_REASON_END_OF_MEDIA_ITEM || !loop.isActive) return
        val time = now()
        // In Titelzeit: Bei doppelter Geschwindigkeit dauert auch eine richtige Schleife nur halb so lang.
        // Die Zeit allein reicht nicht: Titel vom Server laden nach dem Sprung womöglich länger.
        val again = restartedAtMs?.let { (time - it) * player.playbackParameters.speed < AbLoop.MIN_LENGTH_MS } == true
        if (again || player.currentPosition - (loop.startMs ?: 0) < AbLoop.MIN_LENGTH_MS) {
            isJumping = false
            clear()
        } else {
            restartedAtMs = time
            jump()
        }
        player.play()
    }

    override fun onEvents(player: Player, events: Player.Events) {
        if (player.isPlaying || !player.playWhenReady || player.playbackState != Player.STATE_BUFFERING) isJumping = false
    }

    private fun jump() {
        isJumping = true
        player.seekTo(loop.startMs ?: 0)
    }

    private fun update() {
        range.value = AbLoopRange(loop.startMs, loop.endMs)
        val pause = loop.isActive || pauseAtEnd()
        if (player.pauseAtEndOfMediaItems != pause) player.pauseAtEndOfMediaItems = pause
        job?.cancel()
        if (!loop.isActive || !player.isPlaying) return
        job = scope.launch {
            while (isActive && player.isPlaying) {
                val position = player.currentPosition
                if (loop.shouldJump(position)) jump()
                delay(waitMs((loop.endMs ?: return@launch) - position, player.playbackParameters.speed))
            }
        }
    }

    companion object {
        /** Zeit bis zur nächsten Prüfung: genau am Ende, vorher höchstens 200 ms, weil sich die Geschwindigkeit ändern kann. */
        internal fun waitMs(remainingMs: Long, speed: Float): Long =
            if (remainingMs <= 0) 50 else (remainingMs / speed).toLong().coerceIn(5, 200)
    }
}
