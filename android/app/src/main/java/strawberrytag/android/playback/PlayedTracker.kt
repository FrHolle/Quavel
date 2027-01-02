package strawberrytag.android.playback

import androidx.media3.common.MediaItem
import androidx.media3.common.Player
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import strawberrytag.android.resume.AppWorks
import strawberrytag.android.resume.ResumeTracker
import strawberrytag.android.server.ServerAccess

/**
 * Meldet Musiktitel vom Gerät als gehört, sobald sie [LISTEN_MS] am Stück liefen; was nur übersprungen wird, zählt nicht.
 * Nach einer Pause zählt derselbe Titel erneut, damit er mit dem Weiterhören wieder nach oben kommt.
 */
class PlayedTracker(
    private val player: Player,
    private val scope: CoroutineScope,
    private val onPlayed: (Long) -> Unit,
    /** Rücksprung einer A-B-Schleife: weder Pause noch neuer Start. */
    private val loopJumping: () -> Boolean = { false },
    private val listenMs: Long = LISTEN_MS,
    private val songIdOf: (MediaItem) -> Long? = ::musicSongId,
) : Player.Listener {
    private var job: Job? = null

    fun attach() {
        player.addListener(this)
        restart()
    }

    fun detach() {
        job?.cancel()
        player.removeListener(this)
    }

    override fun onMediaItemTransition(mediaItem: MediaItem?, reason: Int) = restart()

    override fun onIsPlayingChanged(isPlaying: Boolean) {
        if (!loopJumping()) restart()
    }

    private fun restart() {
        job?.cancel()
        // Bei lückenlosem Übergang spielt der Player schon und meldet das nicht noch einmal.
        if (!player.isPlaying) return
        val item = player.currentMediaItem ?: return
        job = scope.launch {
            delay(listenMs)
            songIdOf(item)?.let(onPlayed)
        }
    }

    companion object {
        const val LISTEN_MS = 10_000L

        /** ID in der Mediathek; null bei Hörwerken (die haben „Weiterhören“) bei Titeln vom Server und bei Sendern. */
        internal fun musicSongId(item: MediaItem): Long? {
            if (item.isRadio) return null
            if (ServerAccess.isServerUri(item.localConfiguration?.uri)) return null
            if (AppWorks.resolver.value.resolve(ResumeTracker.defaultInput(item)) != null) return null
            return item.mediaId.toLongOrNull()
        }
    }
}
