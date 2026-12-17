package strawberrytag.android.playback

import android.content.Intent
import android.graphics.Bitmap
import android.net.Uri
import androidx.media3.common.AudioAttributes
import androidx.media3.common.C
import androidx.media3.common.Player
import androidx.media3.common.util.UnstableApi
import androidx.media3.exoplayer.source.DefaultMediaSourceFactory
import androidx.annotation.OptIn
import androidx.media3.exoplayer.ExoPlayer
import androidx.media3.session.MediaSession
import androidx.media3.session.MediaSessionService
import androidx.media3.session.SessionCommands
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.launch
import strawberrytag.android.BuildConfig
import strawberrytag.android.data.Artwork
import strawberrytag.android.resume.AppResume
import strawberrytag.android.resume.ResumeTracker
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.sync.AppSync
import strawberrytag.android.widget.PlayerWidget
import strawberrytag.android.widget.WidgetState

/**
 * Wiedergabe im Hintergrund mit Benachrichtigung, Sperrbildschirm, Kopfhörer- und Auto-Steuerung.
 * Lückenlose Wiedergabe ist in ExoPlayer eingebaut.
 */
class PlaybackService : MediaSessionService() {
    private var session: MediaSession? = null
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main)
    private var coverJob: Job? = null
    private var coverUri: Uri? = null
    private var cover: Bitmap? = null
    private var resumeTracker: ResumeTracker? = null
    private var scrobbler: ServerScrobbler? = null

    @OptIn(UnstableApi::class)
    override fun onCreate() {
        super.onCreate()
        ServerAccess.init(this)
        val player = ExoPlayer.Builder(this)
            // Titel vom eigenen Server erst hier in die Adresse mit Anmeldung übersetzen.
            .setMediaSourceFactory(DefaultMediaSourceFactory(ServerStreams.dataSourceFactory(this)))
            .setAudioAttributes(
                AudioAttributes.Builder()
                    .setUsage(C.USAGE_MEDIA)
                    .setContentType(C.AUDIO_CONTENT_TYPE_MUSIC)
                    .build(),
                /* handleAudioFocus = */ true,
            )
            // Kopfhörer abgezogen → Pause.
            .setHandleAudioBecomingNoisy(true)
            .setWakeMode(C.WAKE_MODE_LOCAL)
            .build()
        session = MediaSession.Builder(this, player)
            .setCallback(ForeignControllers)
            .setBitmapLoader(ServerStreams.bitmapLoader(this, scope))
            .build()
        Companion.player = player
        player.addListener(object : Player.Listener {
            override fun onEvents(player: Player, events: Player.Events) {
                if (events.containsAny(
                        Player.EVENT_MEDIA_ITEM_TRANSITION, Player.EVENT_MEDIA_METADATA_CHANGED,
                        Player.EVENT_IS_PLAYING_CHANGED, Player.EVENT_PLAY_WHEN_READY_CHANGED, Player.EVENT_TIMELINE_CHANGED,
                    )
                ) updateWidget(player)
            }
        })
        // Hörpositionen für Hörbücher und Podcasts; eigener Listener, greift auch beim Start über das Widget.
        resumeTracker = ResumeTracker(player, AppResume.store(this), scope).also { it.attach() }
        // Gehörte Titel vom eigenen Server melden, falls eingeschaltet.
        scrobbler = ServerScrobbler(player, scope).also { it.attach() }
        // Abgleich der Hörpositionen mit anderen Geräten, falls eingerichtet.
        AppSync.start(this)
    }

    /** Widget auf den Stand des Players bringen; das Cover wird nur beim Titelwechsel neu geladen. */
    private fun updateWidget(player: Player) {
        val item = player.currentMediaItem
        if (item == null) {
            PlayerWidget.update(this, WidgetState())
            return
        }
        val meta = item.mediaMetadata
        fun push() = PlayerWidget.update(
            this,
            WidgetState(
                title = meta.title?.toString().orEmpty().ifBlank { "Unbekannter Titel" },
                artist = meta.artist?.toString().orEmpty(),
                playing = player.playWhenReady,
                cover = cover,
                active = true,
                source = if (ServerAccess.isServerUri(item.localConfiguration?.uri)) ServerAccess.sourceName() else "",
            ),
        )
        val uri = item.localConfiguration?.uri
        if (uri != coverUri) {
            coverUri = uri
            cover = null
            coverJob?.cancel()
            coverJob = scope.launch {
                cover = uri?.let { Artwork.load(this@PlaybackService, it, 192) }
                push()
            }
        }
        push()
    }

    override fun onGetSession(controllerInfo: MediaSession.ControllerInfo): MediaSession? = session

    override fun onTaskRemoved(rootIntent: Intent?) {
        val player = session?.player
        if (player == null || !player.playWhenReady || player.mediaItemCount == 0) stopSelf()
    }

    override fun onDestroy() {
        resumeTracker?.detach()
        resumeTracker = null
        scrobbler?.detach()
        scrobbler = null
        player = null
        scope.cancel()
        PlayerWidget.update(this, WidgetState())
        session?.run {
            player.release()
            release()
        }
        session = null
        super.onDestroy()
    }

    /**
     * Der Dienst ist exportiert, damit Systemsteuerung, Sperrbildschirm, Bluetooth und Auto ihn erreichen.
     * Andere Apps, die das System nicht als vertrauenswürdig einstuft, dürfen nur steuern
     * (Abspielen, Pause, Springen) und den laufenden Titel sehen, aber weder die Warteschlange lesen
     * noch Titel hinzufügen oder ersetzen.
     */
    private object ForeignControllers : MediaSession.Callback {
        override fun onConnect(session: MediaSession, controller: MediaSession.ControllerInfo): MediaSession.ConnectionResult {
            if (controller.packageName == BuildConfig.APPLICATION_ID || controller.isTrusted) {
                return MediaSession.ConnectionResult.AcceptedResultBuilder(session).build()
            }
            val commands = MediaSession.ConnectionResult.DEFAULT_PLAYER_COMMANDS.buildUpon()
                .removeAll(
                    Player.COMMAND_GET_TIMELINE,
                    Player.COMMAND_SET_MEDIA_ITEM,
                    Player.COMMAND_CHANGE_MEDIA_ITEMS,
                )
                .build()
            return MediaSession.ConnectionResult.AcceptedResultBuilder(session)
                .setAvailablePlayerCommands(commands)
                .setAvailableSessionCommands(SessionCommands.EMPTY)
                .build()
        }
    }

    companion object {
        /** Player des laufenden Dienstes, für die Knöpfe des Widgets; null, wenn der Dienst nicht läuft. */
        @Volatile
        var player: Player? = null
            private set
    }
}
