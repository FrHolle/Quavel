package strawberrytag.android.playback

import androidx.media3.common.MediaItem
import androidx.media3.common.Player
import strawberrytag.android.resume.ResumeTracker
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.server.sync.QueueSnapshot
import strawberrytag.android.server.sync.ServerContent
import strawberrytag.android.server.sync.ServerSync

/** Meldet dem Abgleich mit dem eigenen Server, was vom Server läuft. */
class ServerSyncPlayer(private val player: Player) : Player.Listener {
    fun attach() {
        player.addListener(this)
        enter(player.currentMediaItem)
    }

    fun detach() {
        player.removeListener(this)
        sendQueue(now = true)
    }

    override fun onMediaItemTransition(mediaItem: MediaItem?, reason: Int) {
        enter(mediaItem)
        // Ohne Wiedergabe ist es nur die wiederhergestellte Warteschlange vom letzten Mal.
        if (player.playWhenReady) sendQueue()
    }

    override fun onPlayWhenReadyChanged(playWhenReady: Boolean, reason: Int) {
        if (playWhenReady) played = true else sendQueue()
    }

    private var played = false

    private fun sendQueue(now: Boolean = false) {
        if (!ServerSync.isActive(ServerContent.Queue) || !(played || player.playWhenReady)) return
        val ids = (0 until player.mediaItemCount).map { i -> player.getMediaItemAt(i).localConfiguration?.uri?.let(ServerAccess::trackId) }
        QueueSnapshot.of(ids, player.currentMediaItemIndex, player.currentPosition, System.currentTimeMillis())?.let { ServerSync.queueChanged(it, now) }
    }

    private fun enter(item: MediaItem?) {
        val id = item?.localConfiguration?.uri?.let(ServerAccess::trackId) ?: return
        ServerSync.playing(id, ResumeTracker.defaultInput(item))
    }
}
