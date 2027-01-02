package strawberrytag.android.auto

import android.annotation.SuppressLint
import android.content.Context
import android.os.Bundle
import android.util.Log
import androidx.annotation.OptIn
import androidx.media3.common.Player
import androidx.media3.common.util.UnstableApi
import androidx.media3.session.CommandButton
import androidx.media3.session.MediaSession
import androidx.media3.session.SessionCommand
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.launch
import strawberrytag.android.R
import strawberrytag.android.data.AppLibrary
import strawberrytag.android.data.PlaylistMatcher
import strawberrytag.android.data.PlaylistStore
import strawberrytag.android.data.Song
import strawberrytag.android.playback.RadioItems
import strawberrytag.android.playback.nextRepeatMode
import strawberrytag.android.radio.RadioStation
import strawberrytag.android.radio.RadioStore
import strawberrytag.android.resume.AppResume
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.server.ServerFavorites
import strawberrytag.android.server.SubsonicClient

/**
 * Zusätzliche Knöpfe im Auto und in der Benachrichtigung: bei Musik Zufall, Wiederholen und Favorit,
 * bei Hörwerken zurück, vor und Geschwindigkeit, bei Sendern nur Favorit.
 */
@OptIn(UnstableApi::class)
class AutoButtons(private val context: Context, private val session: MediaSession, private val scope: CoroutineScope) : Player.Listener {
    private val player = session.player
    private val store = PlaylistStore.get(context)
    private val radio = RadioStore.get(context)

    fun attach() {
        player.addListener(this)
        scope.launch { combine(AppResume.currentWork, store.lists, AppLibrary.snapshot, radio.stations, ServerFavorites.ids) { _, _, _, _, _ -> }.collect { update() } }
    }

    override fun onEvents(player: Player, events: Player.Events) {
        if (events.containsAny(
                Player.EVENT_MEDIA_ITEM_TRANSITION, Player.EVENT_SHUFFLE_MODE_ENABLED_CHANGED,
                Player.EVENT_REPEAT_MODE_CHANGED, Player.EVENT_PLAYBACK_PARAMETERS_CHANGED,
            )
        ) update()
    }

    private fun update() {
        val station = station()
        val buttons = if (station != null) listOf(favorite(radio.stations.value.isFavorite(station))) else if (AppResume.currentWork.value != null) spoken() else music()
        if (buttons != session.mediaButtonPreferences) session.setMediaButtonPreferences(buttons)
    }

    private fun music(): List<CommandButton> = listOfNotNull(
        if (player.shuffleModeEnabled) button(CommandButton.ICON_SHUFFLE_ON, SHUFFLE, R.string.auto_shuffle_off)
        else button(CommandButton.ICON_SHUFFLE_OFF, SHUFFLE, R.string.auto_shuffle_on),
        when (player.repeatMode) {
            Player.REPEAT_MODE_ONE -> button(CommandButton.ICON_REPEAT_ONE, REPEAT, R.string.repeat_track)
            Player.REPEAT_MODE_ALL -> button(CommandButton.ICON_REPEAT_ALL, REPEAT, R.string.repeat_queue)
            else -> button(CommandButton.ICON_REPEAT_OFF, REPEAT, R.string.repeat_off)
        },
        song()?.let { favorite(isFavorite(it)) } ?: serverFavorite(),
    )

    private fun favorite(on: Boolean): CommandButton =
        if (on) button(CommandButton.ICON_HEART_FILLED, FAVORITE, R.string.favorite_remove) else button(CommandButton.ICON_HEART_UNFILLED, FAVORITE, R.string.favorite_add)

    private fun serverTrack(): String? = player.currentMediaItem?.localConfiguration?.uri?.let(ServerAccess::trackId)

    /** Herz für einen Titel vom Server; fehlt, bis dessen Favoriten geladen sind. */
    private fun serverFavorite(): CommandButton? {
        val id = serverTrack() ?: return null
        val ids = ServerFavorites.ids.value
        // Je Titel höchstens ein Versuch, damit ein nicht erreichbarer Server nicht ständig gefragt wird.
        if (ids == null && askedFor != id) {
            askedFor = id
            onServer { ServerFavorites.load(it) }
        }
        return ids?.let { favorite(id in it) }
    }

    private var askedFor: String? = null
    private var toggling: Job? = null

    private fun onServer(action: suspend (SubsonicClient) -> Unit): Job = scope.launch {
        val client = ServerAccess.client() ?: return@launch
        try {
            action(client)
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            Log.w("AutoButtons", "Favorit nicht möglich: ${e.javaClass.simpleName}")
        }
    }

    private fun toggleServerFavorite(id: String) {
        if (toggling?.isActive != true) toggling = onServer { ServerFavorites.toggle(it, id) }
    }

    private fun station(): RadioStation? = RadioItems.of(player.currentMediaItem?.mediaId)

    private fun spoken(): List<CommandButton> {
        val speed = player.playbackParameters.speed
        return listOf(
            button(CommandButton.ICON_SKIP_BACK_10, BACK, R.string.auto_back, CommandButton.SLOT_BACK_SECONDARY, CommandButton.SLOT_OVERFLOW),
            button(CommandButton.ICON_SKIP_FORWARD_30, FORWARD, R.string.auto_forward, CommandButton.SLOT_FORWARD_SECONDARY, CommandButton.SLOT_OVERFLOW),
            button(speedIcon(speed), SPEED, R.string.speed),
        )
    }

    /** Ohne Platz im Überlaufmenü ließe Media3 einen Knopf für Android Auto und die Benachrichtigung weg. */
    @SuppressLint("WrongConstant")
    private fun button(icon: Int, command: String, name: Int, vararg slots: Int = intArrayOf(CommandButton.SLOT_OVERFLOW)): CommandButton =
        CommandButton.Builder(icon).setSessionCommand(SessionCommand(command, Bundle.EMPTY)).setDisplayName(context.getString(name)).setSlots(*slots).build()

    /** Laufender Titel aus der Bibliothek; null bei Titeln vom Server und bei „Öffnen mit“. */
    private fun song(): Song? = player.currentMediaItem?.mediaId?.toLongOrNull()?.let { id -> AppLibrary.snapshot.value.songs.firstOrNull { it.id == id } }

    private fun isFavorite(song: Song): Boolean {
        val matcher = PlaylistMatcher(listOf(song))
        return store.lists.value.first { it.isFavorites }.entries.any { matcher.find(it) != null }
    }

    /** False, wenn der Befehl nicht von hier stammt. */
    fun run(command: String): Boolean {
        when (command) {
            SHUFFLE -> player.shuffleModeEnabled = !player.shuffleModeEnabled
            REPEAT -> player.repeatMode = nextRepeatMode(player.repeatMode)
            FAVORITE -> station()?.let { radio.setFavorite(it, !radio.stations.value.isFavorite(it)) } ?: song()?.let { store.setFavorite(it, !isFavorite(it)) } ?: serverTrack()?.let(::toggleServerFavorite)
            BACK -> player.seekTo((player.currentPosition - BACK_MS).coerceAtLeast(0))
            FORWARD -> if (player.duration > 0) player.seekTo((player.currentPosition + FORWARD_MS).coerceAtMost(player.duration))
            SPEED -> player.setPlaybackSpeed(nextSpeed(player.playbackParameters.speed))
            else -> return false
        }
        return true
    }

    companion object {
        private const val SHUFFLE = "quavel.shuffle"
        private const val REPEAT = "quavel.repeat"
        private const val FAVORITE = "quavel.favorite"
        private const val BACK = "quavel.back"
        private const val FORWARD = "quavel.forward"
        private const val SPEED = "quavel.speed"
        private const val BACK_MS = 10_000L
        private const val FORWARD_MS = 30_000L
        private val speeds = listOf(1f, 1.2f, 1.5f, 1.8f, 2f)

        val commands: List<SessionCommand> by lazy { listOf(SHUFFLE, REPEAT, FAVORITE, BACK, FORWARD, SPEED).map { SessionCommand(it, Bundle.EMPTY) } }

        /** Nächste Stufe über [speed], nach der höchsten wieder normal. */
        internal fun nextSpeed(speed: Float): Float = speeds.firstOrNull { it > speed + 0.01f } ?: speeds.first()

        private fun speedIcon(speed: Float): Int = when (Math.round(speed * 10)) {
            10 -> CommandButton.ICON_PLAYBACK_SPEED_1_0
            12 -> CommandButton.ICON_PLAYBACK_SPEED_1_2
            15 -> CommandButton.ICON_PLAYBACK_SPEED_1_5
            18 -> CommandButton.ICON_PLAYBACK_SPEED_1_8
            20 -> CommandButton.ICON_PLAYBACK_SPEED_2_0
            else -> CommandButton.ICON_PLAYBACK_SPEED
        }
    }
}
