package strawberrytag.android.playback

import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Intent
import android.graphics.Bitmap
import android.net.Uri
import androidx.media3.common.AudioAttributes
import androidx.media3.common.C
import androidx.media3.common.Player
import androidx.media3.common.util.UnstableApi
import androidx.media3.exoplayer.source.DefaultMediaSourceFactory
import androidx.annotation.OptIn
import androidx.media3.exoplayer.DefaultRenderersFactory
import androidx.media3.exoplayer.ExoPlayer
import androidx.media3.session.DefaultMediaNotificationProvider
import androidx.media3.session.MediaSession
import androidx.media3.session.MediaSessionService
import androidx.media3.session.SessionCommands
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.withContext
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.launch
import strawberrytag.android.BuildConfig
import strawberrytag.android.MainActivity
import strawberrytag.android.R
import strawberrytag.android.data.Artwork
import strawberrytag.android.data.MediaStoreLibrary
import strawberrytag.android.data.PlayHistory
import strawberrytag.android.resume.AppResume
import strawberrytag.android.resume.AppWorks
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
    private var playedTracker: PlayedTracker? = null
    private var queueFile: QueueFile? = null
    private var abLoop: AbLoopPlayer? = null
    private var saveJob: Job? = null
    private var positionJob: Job? = null

    @OptIn(UnstableApi::class)
    override fun onCreate() {
        super.onCreate()
        ServerAccess.init(this)
        val player = ExoPlayer.Builder(this, DefaultRenderersFactory(this).setExtensionRendererMode(DefaultRenderersFactory.EXTENSION_RENDERER_MODE_ON))
            // Titel vom eigenen Server erst hier in die Adresse mit Anmeldung übersetzen.
            .setMediaSourceFactory(DefaultMediaSourceFactory(ServerStreams.dataSourceFactory(this), MidiExtractors()))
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
        session = MediaSession.Builder(this, PlayNextPlayer(player))
            .setCallback(ForeignControllers)
            .setBitmapLoader(ServerStreams.bitmapLoader(this, scope))
            // Antippen des Players in den Benachrichtigungen öffnet die App.
            .setSessionActivity(
                PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE),
            )
            .build()
        Companion.player = player
        service = this
        val loop = AbLoopPlayer(player, scope, abLoopFlow).also { abLoop = it }
        player.addListener(object : Player.Listener {
            override fun onEvents(player: Player, events: Player.Events) {
                if (events.containsAny(
                        Player.EVENT_MEDIA_ITEM_TRANSITION, Player.EVENT_MEDIA_METADATA_CHANGED,
                        Player.EVENT_IS_PLAYING_CHANGED, Player.EVENT_PLAY_WHEN_READY_CHANGED, Player.EVENT_TIMELINE_CHANGED,
                    )
                ) updateWidget(player)
                if (events.containsAny(
                        Player.EVENT_TIMELINE_CHANGED, Player.EVENT_MEDIA_ITEM_TRANSITION, Player.EVENT_PLAY_WHEN_READY_CHANGED,
                        Player.EVENT_SHUFFLE_MODE_ENABLED_CHANGED, Player.EVENT_REPEAT_MODE_CHANGED,
                    )
                ) scheduleSaveQueue()
                // Der Rücksprung einer A-B-Schleife ist weder Pause noch neue Stelle; sonst würde bei jeder Runde gespeichert.
                if (loop.isJumping && player.playWhenReady) return
                if (events.containsAny(Player.EVENT_IS_PLAYING_CHANGED, Player.EVENT_POSITION_DISCONTINUITY)) scheduleSaveQueue()
                if (events.containsAny(Player.EVENT_IS_PLAYING_CHANGED, Player.EVENT_PLAY_WHEN_READY_CHANGED)) {
                    if (player.isPlaying) startPositionSaver() else positionJob?.cancel()
                }
            }
        })
        AppWorks.reload(this)
        // Beim Start über das Widget kennt sonst niemand die Alben der Bibliothek.
        if (!AppWorks.hasLibrary) scope.launch {
            runCatching { MediaStoreLibrary(this@PlaybackService).load() }.onSuccess { AppWorks.setLibrary(this@PlaybackService, it.songs) }
        }
        // Hörpositionen für Hörbücher und Podcasts; eigener Listener, greift auch beim Start über das Widget.
        resumeTracker = ResumeTracker(player, AppResume.store(this), scope, resolver = { AppWorks.resolver.value },
            ask = { AppResume.askBeforeResume(this) }, prompt = AppResume.prompt,
            enabled = { AppResume.enabled(this) }, musicNormalSpeed = { AppResume.musicNormalSpeed(this) },
            takeChosenPosition = AppResume::takeChosenPosition, currentWork = AppResume.currentWork,
            loopJumping = { loop.isJumping }).also { it.attach() }
        // Gehörte Titel vom eigenen Server melden, falls eingeschaltet.
        scrobbler = ServerScrobbler(player, scope, loopJumping = { loop.isJumping }).also { it.attach() }
        // Zuletzt gehörte Musik für die Sortierung der Titelliste.
        playedTracker = PlayedTracker(player, scope, { PlayHistory.get(this).mark(it) }, loopJumping = { loop.isJumping }).also { it.attach() }
        // Nach allen anderen, siehe AbLoopPlayer.isJumping.
        loop.attach()
        // Nach dem Tracker, damit er den wiederhergestellten Titel wie einen gewählten sieht und die Stelle nicht überschreibt.
        queueFile = QueueFile(this).also { restoreQueue(player, it) }
        // Abgleich der Hörpositionen mit anderen Geräten, falls eingerichtet.
        AppSync.start(this)
    }

    /** Zuletzt gespielte Warteschlange angehalten an der gemerkten Stelle laden, damit sie nach dem Beenden weiter im Player ist. */
    private fun restoreQueue(player: Player, file: QueueFile) {
        if (player.mediaItemCount > 0) return
        val saved = file.read() ?: return
        player.shuffleModeEnabled = saved.shuffle
        player.repeatMode = saved.repeatMode
        player.setMediaItems(saved.items, saved.index, saved.positionMs)
        player.playWhenReady = false
        player.prepare()
    }

    /** Warteschlange kurz nach einer Änderung speichern; mehrere Änderungen hintereinander werden einmal gespeichert. */
    private fun scheduleSaveQueue() {
        saveJob?.cancel()
        saveJob = scope.launch {
            delay(SAVE_DELAY_MS)
            saveQueue()
        }
    }

    /** Während der Wiedergabe regelmäßig die Stelle sichern, falls Android den Dienst ohne onDestroy beendet. */
    private fun startPositionSaver() {
        positionJob?.cancel()
        positionJob = scope.launch {
            while (isActive) {
                delay(POSITION_SAVE_MS)
                saveQueue()
            }
        }
    }

    private suspend fun saveQueue() {
        val player = session?.player ?: return
        val file = queueFile ?: return
        if (player.mediaItemCount == 0) {
            withContext(Dispatchers.IO) { file.delete() }
            return
        }
        val saved = QueueFile.snapshot(player)
        withContext(Dispatchers.IO + NonCancellable) { file.write(saved) }
    }

    /** Synchron beim Beenden, der Scope wird danach abgebrochen. */
    private fun saveQueueNow() {
        val player = session?.player ?: return
        val file = queueFile ?: return
        saveJob?.cancel()
        positionJob?.cancel()
        if (player.mediaItemCount == 0) file.delete()
        else file.write(QueueFile.snapshot(player))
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
                title = meta.title?.toString().orEmpty().ifBlank { getString(R.string.unknown_song) },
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

    override fun onTaskRemoved(rootIntent: Intent?) = closeUnlessPlaying()

    /** App weggewischt: weiterspielen, solange der Player in den Benachrichtigungen steht, sonst anhalten und beenden. */
    @OptIn(UnstableApi::class)
    private fun closeUnlessPlaying() {
        saveQueueNow()
        val player = session?.player
        val playing = player != null && player.playWhenReady && player.mediaItemCount > 0 &&
            (player.playbackState == Player.STATE_READY || player.playbackState == Player.STATE_BUFFERING)
        if (playing && isInNotifications()) return
        pauseAllPlayersAndStopSelf()
        // Android beendet den Prozess oft, bevor onDestroy läuft; der Player bliebe dann mit toten Knöpfen stehen.
        removeNotification()
    }

    @OptIn(UnstableApi::class)
    private fun removeNotification() {
        stopForeground(STOP_FOREGROUND_REMOVE)
        getSystemService(NotificationManager::class.java).cancel(DefaultMediaNotificationProvider.DEFAULT_NOTIFICATION_ID)
    }

    @OptIn(UnstableApi::class)
    private fun isInNotifications(): Boolean =
        getSystemService(NotificationManager::class.java).activeNotifications
            .any { it.id == DefaultMediaNotificationProvider.DEFAULT_NOTIFICATION_ID }

    override fun onDestroy() {
        service = null
        saveQueueNow()
        resumeTracker?.detach()
        resumeTracker = null
        scrobbler?.detach()
        scrobbler = null
        playedTracker?.detach()
        playedTracker = null
        abLoop?.detach()
        abLoop = null
        player = null
        scope.cancel()
        PlayerWidget.update(this, WidgetState())
        session?.run {
            removeSession(this)
            player.release()
            release()
        }
        session = null
        super.onDestroy()
        removeNotification()
    }

    /**
     * Der Dienst ist exportiert, damit Systemsteuerung, Sperrbildschirm, Bluetooth und Auto ihn erreichen.
     * Andere Apps, die das System nicht als vertrauenswürdig einstuft, dürfen nur steuern
     * (Abspielen, Pause, Springen) und den laufenden Titel sehen, aber weder die Warteschlange lesen
     * noch Titel hinzufügen oder ersetzen, und keine Einstellungen wie Geschwindigkeit oder Lautstärke ändern.
     */
    @OptIn(UnstableApi::class)
    private object ForeignControllers : MediaSession.Callback {
        override fun onConnect(session: MediaSession, controller: MediaSession.ControllerInfo): MediaSession.ConnectionResult {
            if (controller.packageName == BuildConfig.APPLICATION_ID || controller.isTrusted) {
                return MediaSession.ConnectionResult.AcceptedResultBuilder(session).build()
            }
            return MediaSession.ConnectionResult.AcceptedResultBuilder(session)
                .setAvailablePlayerCommands(FOREIGN_COMMANDS)
                .setAvailableSessionCommands(SessionCommands.EMPTY)
                .build()
        }

        /** Aufgezählt, was erlaubt ist, damit neue Befehle der Bibliothek nicht von selbst dazukommen. */
        private val FOREIGN_COMMANDS = Player.Commands.Builder().addAll(
            Player.COMMAND_PLAY_PAUSE,
            Player.COMMAND_PREPARE,
            Player.COMMAND_STOP,
            Player.COMMAND_SEEK_TO_DEFAULT_POSITION,
            Player.COMMAND_SEEK_IN_CURRENT_MEDIA_ITEM,
            Player.COMMAND_SEEK_TO_PREVIOUS_MEDIA_ITEM,
            Player.COMMAND_SEEK_TO_PREVIOUS,
            Player.COMMAND_SEEK_TO_NEXT_MEDIA_ITEM,
            Player.COMMAND_SEEK_TO_NEXT,
            Player.COMMAND_SEEK_BACK,
            Player.COMMAND_SEEK_FORWARD,
            Player.COMMAND_GET_CURRENT_MEDIA_ITEM,
            Player.COMMAND_GET_METADATA,
        ).build()
    }

    companion object {
        private const val SAVE_DELAY_MS = 1_000L
        private const val POSITION_SAVE_MS = 15_000L

        /** Player des laufenden Dienstes, für die Knöpfe des Widgets; null, wenn der Dienst nicht läuft. */
        @Volatile
        var player: Player? = null
            private set

        private var service: PlaybackService? = null

        private val abLoopFlow = MutableStateFlow(AbLoopRange())

        /** A-B-Schleife des laufenden Titels. */
        val abLoopRange: StateFlow<AbLoopRange> = abLoopFlow.asStateFlow()

        /** Zum Setzen der Schleife auf dem Hauptthread; null, wenn der Dienst nicht läuft. */
        val abLoopPlayer: AbLoopPlayer? get() = service?.abLoop

        /** Die Oberfläche wurde geschlossen, auf dem Hauptthread aufrufen. */
        fun onAppClosed() {
            service?.closeUnlessPlaying()
        }
    }
}
