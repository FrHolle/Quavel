package strawberrytag.android.playback

import androidx.annotation.OptIn
import androidx.media3.common.MediaItem
import androidx.media3.common.Player
import androidx.media3.common.util.UnstableApi

/**
 * Zählt einen Musiktitel vom Gerät, wenn er bis zum Ende lief, wie am Desktop: beim Übergang zum nächsten, bei Wiederholung, am Ende der
 * Warteschlange und wenn der Sleep-Timer am Ende des Titels anhält.
 */
class PlayCounter(
    private val player: Player,
    private val onPlayed: (Long) -> Unit,
    /** Eine A-B-Schleife hält am Ende des Titels an, um zurückzuspringen; das ist kein Ende. */
    private val loopActive: () -> Boolean = { false },
    private val songIdOf: (MediaItem) -> Long? = PlayedTracker::musicSongId,
) : Player.Listener {
    /** Erst dann kann ein Ende von der Wiedergabe kommen und nicht vom Laden einer alten Warteschlange. */
    private var played = false
    /** Am Ende angehalten und schon gezählt; der Übergang beim Weiterhören zählt nicht noch einmal. */
    private var counted = false

    fun attach() {
        played = player.isPlaying
        player.addListener(this)
    }

    private fun count(item: MediaItem?) {
        item?.let(songIdOf)?.let(onPlayed)
    }

    override fun onIsPlayingChanged(isPlaying: Boolean) {
        if (isPlaying) played = true
    }

    override fun onPlayWhenReadyChanged(playWhenReady: Boolean, reason: Int) {
        if (playWhenReady || reason != Player.PLAY_WHEN_READY_CHANGE_REASON_END_OF_MEDIA_ITEM || loopActive() || counted) return
        counted = true
        count(player.currentMediaItem)
    }

    @OptIn(UnstableApi::class)
    override fun onPositionDiscontinuity(oldPosition: Player.PositionInfo, newPosition: Player.PositionInfo, reason: Int) {
        if (reason == Player.DISCONTINUITY_REASON_AUTO_TRANSITION && !counted) count(oldPosition.mediaItem)
        counted = false
    }

    override fun onPlaybackStateChanged(playbackState: Int) {
        if (playbackState != Player.STATE_ENDED) return
        if (played && !counted) count(player.currentMediaItem)
        played = false
        counted = false
    }
}
