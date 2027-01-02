package strawberrytag.android.playback

import androidx.media3.common.MediaItem
import androidx.media3.common.Player
import strawberrytag.android.resume.ResumeTracker
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.server.sync.ServerSync

/** Meldet dem Abgleich mit dem eigenen Server, was vom Server läuft. */
class ServerSyncPlayer(private val player: Player) : Player.Listener {
    fun attach() {
        player.addListener(this)
        enter(player.currentMediaItem)
    }

    override fun onMediaItemTransition(mediaItem: MediaItem?, reason: Int) = enter(mediaItem)

    private fun enter(item: MediaItem?) {
        val id = item?.localConfiguration?.uri?.let(ServerAccess::trackId) ?: return
        ServerSync.playing(id, ResumeTracker.defaultInput(item))
    }
}
