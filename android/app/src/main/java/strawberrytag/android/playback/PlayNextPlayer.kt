package strawberrytag.android.playback

import androidx.annotation.OptIn
import androidx.media3.common.ForwardingPlayer
import androidx.media3.common.MediaItem
import androidx.media3.common.PlaybackException
import androidx.media3.common.Player
import androidx.media3.common.util.UnstableApi
import androidx.media3.exoplayer.ExoPlayer
import androidx.media3.exoplayer.source.ShuffleOrder
import kotlin.random.Random

/**
 * Player für die Sitzung: „Als Nächstes“ gilt auch bei Zufall. ExoPlayer selbst reiht neue Titel dann an zufälliger Stelle ein.
 * Die Reihenfolge wird auch bei ausgeschaltetem Zufall gesetzt, damit sie stimmt, wenn er danach eingeschaltet wird.
 * Fehler gehen ohne Einzelheiten an die Sitzung, siehe [withoutDetails], und bei Sendern fehlen Springen und Tempo, siehe [radioCommands].
 */
@OptIn(UnstableApi::class)
class PlayNextPlayer(private val player: ExoPlayer) : ForwardingPlayer(player) {
    private val listeners = HashMap<Player.Listener, Player.Listener>()

    override fun addListener(listener: Player.Listener) = super.addListener(listeners.getOrPut(listener) { withCleanErrors(listener, ::allowed) })

    private fun allowed(commands: Player.Commands): Player.Commands =
        if (player.currentMediaItem?.isRadio == true) radioCommands(commands, player.hasPreviousMediaItem(), player.hasNextMediaItem()) else commands

    override fun getAvailableCommands(): Player.Commands = allowed(super.getAvailableCommands())

    override fun isCommandAvailable(command: Int): Boolean = availableCommands.contains(command)

    override fun removeListener(listener: Player.Listener) = super.removeListener(listeners.remove(listener) ?: listener)

    override fun getPlayerError(): PlaybackException? = super.getPlayerError()?.let(::withoutDetails)

    override fun addMediaItems(index: Int, mediaItems: List<MediaItem>) {
        val before = player.mediaItemCount
        super.addMediaItems(index, mediaItems)
        if (mediaItems.firstOrNull()?.playNext != true) return
        val start = index.coerceAtMost(before)
        player.setShuffleOrder(player.shuffleOrder.withNext(player.currentMediaItemIndex, start until start + mediaItems.size))
    }

    /** ExoPlayer lässt die Zufallsreihenfolge beim Verschieben an den Stellen statt an den Titeln; Titel kämen dann doppelt oder gar nicht. */
    override fun moveMediaItem(currentIndex: Int, newIndex: Int) {
        val order = player.shuffleOrder
        super.moveMediaItem(currentIndex, newIndex)
        val to = newIndex.coerceAtMost(player.mediaItemCount - 1)
        if (currentIndex in 0 until player.mediaItemCount && currentIndex != to) player.setShuffleOrder(order.withMove(currentIndex, to))
    }
}

@OptIn(UnstableApi::class)
private fun ShuffleOrder.indices(): Sequence<Int> = generateSequence(firstIndex.takeIf { it >= 0 }) { i -> getNextIndex(i).takeIf { it >= 0 } }

/** Dieselbe Zufallsreihenfolge der Titel, nachdem einer in der Warteschlange von [from] nach [to] gerückt ist. */
@OptIn(UnstableApi::class)
internal fun ShuffleOrder.withMove(from: Int, to: Int): ShuffleOrder {
    val order = indices().map { i ->
        when {
            i == from -> to
            i in (from + 1)..to -> i - 1
            i in to until from -> i + 1
            else -> i
        }
    }
    return ShuffleOrder.DefaultShuffleOrder(order.toList().toIntArray(), Random.nextLong())
}

/** Dieselbe Zufallsreihenfolge, aber mit den Einträgen [added] der Reihe nach direkt hinter [current]. */
@OptIn(UnstableApi::class)
internal fun ShuffleOrder.withNext(current: Int, added: IntRange): ShuffleOrder {
    val order = indices().filterTo(ArrayList(length)) { it !in added }
    order.addAll(order.indexOf(current) + 1, added.toList())
    return ShuffleOrder.DefaultShuffleOrder(order.toIntArray(), Random.nextLong())
}
