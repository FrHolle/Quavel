package strawberrytag.android.playback

import androidx.annotation.OptIn
import androidx.media3.common.ForwardingPlayer
import androidx.media3.common.MediaItem
import androidx.media3.common.util.UnstableApi
import androidx.media3.exoplayer.ExoPlayer
import androidx.media3.exoplayer.source.ShuffleOrder
import kotlin.random.Random

/**
 * Player für die Sitzung: „Als Nächstes“ gilt auch bei Zufall. ExoPlayer selbst reiht neue Titel dann an zufälliger Stelle ein.
 * Die Reihenfolge wird auch bei ausgeschaltetem Zufall gesetzt, damit sie stimmt, wenn er danach eingeschaltet wird.
 */
@OptIn(UnstableApi::class)
class PlayNextPlayer(private val player: ExoPlayer) : ForwardingPlayer(player) {
    override fun addMediaItems(index: Int, mediaItems: List<MediaItem>) {
        val before = player.mediaItemCount
        super.addMediaItems(index, mediaItems)
        if (mediaItems.firstOrNull()?.playNext != true) return
        val start = index.coerceAtMost(before)
        player.setShuffleOrder(player.shuffleOrder.withNext(player.currentMediaItemIndex, start until start + mediaItems.size))
    }
}

/** Dieselbe Zufallsreihenfolge, aber mit den Einträgen [added] der Reihe nach direkt hinter [current]. */
@OptIn(UnstableApi::class)
internal fun ShuffleOrder.withNext(current: Int, added: IntRange): ShuffleOrder {
    val order = generateSequence(firstIndex.takeIf { it >= 0 }) { i -> getNextIndex(i).takeIf { it >= 0 } }.filterTo(ArrayList(length)) { it !in added }
    order.addAll(order.indexOf(current) + 1, added.toList())
    return ShuffleOrder.DefaultShuffleOrder(order.toIntArray(), Random.nextLong())
}
