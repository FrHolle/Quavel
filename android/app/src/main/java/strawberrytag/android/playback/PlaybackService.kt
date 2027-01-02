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
import androidx.media3.session.MediaLibraryService
import androidx.media3.session.MediaSession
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
import strawberrytag.android.MainActivity
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.analyzer.AnalyzerRenderersFactory
import strawberrytag.android.auto.AutoButtons
import strawberrytag.android.auto.AutoCallback
import strawberrytag.android.auto.CarState
import strawberrytag.android.data.AppLibrary
import strawberrytag.android.data.Artwork
import strawberrytag.android.data.PlayHistory
import strawberrytag.android.radio.RadioBrowser
import strawberrytag.android.radio.RadioSettings
import strawberrytag.android.radio.RadioStation
import strawberrytag.android.resume.AppResume
import strawberrytag.android.resume.AppWorks
import strawberrytag.android.resume.ResumeTracker
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.server.sync.ServerSync
import strawberrytag.android.sync.AppSync
import strawberrytag.android.widget.PlayerWidget
import strawberrytag.android.widget.WidgetAnalyzer
import strawberrytag.android.widget.WidgetState

/**
 * Wiedergabe im Hintergrund mit Benachrichtigung, Sperrbildschirm, Kopfhörer- und Auto-Steuerung.
 * Lückenlose Wiedergabe ist in ExoPlayer eingebaut.
 */
class PlaybackService : MediaLibraryService() {
    private var session: MediaLibrarySession? = null
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main)
    private var coverJob: Job? = null
    private var coverUri: Uri? = null
    private var cover: Bitmap? = null
    private var coverSize = 0
    private var resumeTracker: ResumeTracker? = null
    private var scrobbler: ServerScrobbler? = null
    private var serverSync: ServerSyncPlayer? = null
    private var playedTracker: PlayedTracker? = null
    private var queueFile: QueueFile? = null
    private var abLoop: AbLoopPlayer? = null
    private var sleepTimer: SleepTimer? = null
    private var saveJob: Job? = null
    private var positionJob: Job? = null
    private var car: CarState? = null
    private var widgetAnalyzer: WidgetAnalyzer? = null

    @OptIn(UnstableApi::class)
    override fun onCreate() {
        super.onCreate()
        ServerAccess.init(this)
        ReplayGainSettings.load(this)
        var radio: RadioPlayback? = null
        val files = DefaultMediaSourceFactory(ServerStreams.dataSourceFactory(this), MidiExtractors()).setLoadErrorHandlingPolicy(PatientLoading())
        val player = ExoPlayer.Builder(this, AnalyzerRenderersFactory(this).setExtensionRendererMode(DefaultRenderersFactory.EXTENSION_RENDERER_MODE_ON))
            // Titel vom eigenen Server erst hier in die Adresse mit Anmeldung übersetzen.
            .setMediaSourceFactory(RadioSources(files) { radio?.played == true })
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
        val menu = AutoCallback(this, scope)
        val session = MediaLibrarySession.Builder(this, PlayNextPlayer(player), menu)
            .setBitmapLoader(RadioBitmapLoader(this, scope, ServerStreams.bitmapLoader(this, scope)))
            // Antippen des Players in den Benachrichtigungen öffnet die App.
            .setSessionActivity(
                PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE),
            )
            .build()
            .also { this.session = it }
        val car = CarState(this, scope).also { it.start(); this.car = it }
        Companion.player = player
        service = this
        sleepTimer = SleepTimer(scope, sleepFlow, player::pause)
        val loop = AbLoopPlayer(player, scope, abLoopFlow, pauseAtEnd = { sleepAtEndFlow.value }).also { abLoop = it }
        radio = RadioPlayback(player, ::reportStart).also { it.attach() }
        player.addListener(PlaybackProblems(player, problemFlow) { radio.played })
        player.addListener(object : Player.Listener {
            // Sleep-Timer „Ende des Titels“: Der Player hat angehalten, danach läuft es wieder normal.
            override fun onPlayWhenReadyChanged(playWhenReady: Boolean, reason: Int) {
                if (!playWhenReady && reason == Player.PLAY_WHEN_READY_CHANGE_REASON_END_OF_MEDIA_ITEM && !loop.isActive) sleepAtEnd(false)
            }

            override fun onPlaybackStateChanged(playbackState: Int) {
                if (playbackState == Player.STATE_ENDED) sleepAtEnd(false)
            }
        })
        player.addListener(object : Player.Listener {
            override fun onEvents(player: Player, events: Player.Events) {
                if (events.containsAny(Player.EVENT_TIMELINE_CHANGED, Player.EVENT_MEDIA_ITEM_TRANSITION)) keepAwake(player as ExoPlayer)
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
        // Beim Start über das Widget oder aus dem Auto kennt sonst niemand die Alben der Bibliothek.
        AppLibrary.ensureLoaded(this)
        menu.watch(session)
        menu.buttons = AutoButtons(this, session, scope).also { it.attach() }
        // Hörpositionen für Hörbücher und Podcasts; eigener Listener, greift auch beim Start über das Widget.
        resumeTracker = ResumeTracker(player, AppResume.store(this), scope, resolver = { AppWorks.resolver.value },
            // Im Auto wäre die Rückfrage nicht zu sehen, nur 5 Sekunden Stille.
            ask = { AppResume.askBeforeResume(this) && !car.connected }, prompt = AppResume.prompt,
            enabled = { AppResume.enabled(this) }, musicNormalSpeed = { AppResume.musicNormalSpeed(this) },
            takeChosenPosition = AppResume::takeChosenPosition, currentWork = AppResume.currentWork,
            loopJumping = { loop.isJumping }).also { it.attach() }
        // Gehörte Titel vom eigenen Server melden, falls eingeschaltet.
        scrobbler = ServerScrobbler(player, scope, loopJumping = { loop.isJumping }).also { it.attach() }
        ServerSync.start(this)
        serverSync = ServerSyncPlayer(player).also { it.attach() }
        // Zuletzt gehörte Musik für die Sortierung der Titelliste.
        playedTracker = PlayedTracker(player, scope, { PlayHistory.get(this).mark(it); AppSync.listened(it) }, loopJumping = { loop.isJumping }).also { it.attach() }
        // Abspielzähler, nur wenn ein Titel bis zum Ende lief.
        PlayCounter(player, AppSync::played, loopActive = { loop.isActive }).attach()
        widgetAnalyzer = WidgetAnalyzer(this, player, scope).also { it.attach() }
        // Nach allen anderen, siehe AbLoopPlayer.isJumping.
        loop.attach()
        // Nach dem Tracker, damit er den wiederhergestellten Titel wie einen gewählten sieht und die Stelle nicht überschreibt.
        queueFile = QueueFile(this).also { restoreQueue(player, it) }
        // Abgleich der Hörpositionen mit anderen Geräten, falls eingerichtet.
        AppSync.start(this)
    }

    /**
     * Beim Streamen darf mit dem Bildschirm nicht auch das WLAN einschlafen; Dateien auf dem Gerät brauchen es nicht.
     * Der nächste Titel zählt mit, weil er schon vor dem Ende des laufenden geladen wird.
     */
    @OptIn(UnstableApi::class)
    private fun keepAwake(player: ExoPlayer) {
        val next = player.nextMediaItemIndex
        val streams = listOfNotNull(player.currentMediaItem, if (next == C.INDEX_UNSET) null else player.getMediaItemAt(next))
            .any { it.isRadio || ServerAccess.isServerUri(it.localConfiguration?.uri) }
        player.setWakeMode(if (streams) C.WAKE_MODE_NETWORK else C.WAKE_MODE_LOCAL)
    }

    /** Nur Sender aus dem Verzeichnis, und nur, wenn es eingeschaltet ist. */
    private fun reportStart(station: RadioStation) {
        if (station.source == RadioStation.Source.BROWSER && RadioSettings.reportStarts(this)) scope.launch { radioBrowser.reportStart(station) }
    }

    private val radioBrowser by lazy { RadioBrowser() }

    /** Zuletzt gespielte Warteschlange angehalten an der gemerkten Stelle laden, damit sie nach dem Beenden weiter im Player ist. */
    private fun restoreQueue(player: Player, file: QueueFile) {
        if (player.mediaItemCount > 0) return
        val saved = file.read() ?: return
        player.shuffleModeEnabled = saved.shuffle
        player.repeatMode = saved.repeatMode
        player.setMediaItems(saved.items, saved.index, saved.positionMs)
        player.playWhenReady = false
        // Ein Sender wird erst verbunden, wenn er wieder laufen soll, siehe RadioPlayback.
        if (player.currentMediaItem?.isRadio != true) player.prepare()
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
                artist = (if (item.isRadio) listOfNotNull(meta.artist, meta.station.takeIf { it != meta.title }).map { it.toString() }.distinct().joinToString(" · ") else meta.artist?.toString().orEmpty()),
                playing = player.playWhenReady,
                cover = cover,
                active = true,
                skips = !item.isRadio || player.mediaItemCount > 1,
                source = if (ServerAccess.isServerUri(item.localConfiguration?.uri)) ServerAccess.sourceName() else "",
            ),
        )
        val uri = if (item.isRadio) meta.artworkUri else item.localConfiguration?.uri
        val size = PlayerWidget.coverSize(this)
        if (uri != coverUri || size > coverSize) {
            if (uri != coverUri) cover = null
            coverUri = uri
            coverSize = size
            coverJob?.cancel()
            coverJob = scope.launch {
                cover = uri?.let { Artwork.load(this@PlaybackService, it, size) }
                push()
            }
        }
        push()
    }

    override fun onGetSession(controllerInfo: MediaSession.ControllerInfo): MediaLibrarySession? = session

    override fun onTaskRemoved(rootIntent: Intent?) = closeUnlessPlaying()

    /** App weggewischt: weiterspielen, solange der Player in den Benachrichtigungen steht, sonst anhalten und beenden. */
    @OptIn(UnstableApi::class)
    private fun closeUnlessPlaying() {
        saveQueueNow()
        // Im Auto geht die Bedienung ohne die App weiter, auch nach einer Pause.
        if (car?.connected == true) return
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
        car?.stop()
        car = null
        saveQueueNow()
        resumeTracker?.detach()
        resumeTracker = null
        scrobbler?.detach()
        scrobbler = null
        serverSync?.detach()
        serverSync = null
        playedTracker?.detach()
        playedTracker = null
        widgetAnalyzer?.detach()
        widgetAnalyzer = null
        abLoop?.detach()
        abLoop = null
        sleepTimer?.stop()
        sleepTimer = null
        sleepAtEndFlow.value = false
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

        private val problemFlow = MutableStateFlow<UiText?>(null)

        /** Letzter Fehler der Wiedergabe, bis die Oberfläche ihn gezeigt hat. */
        val problem: StateFlow<UiText?> = problemFlow.asStateFlow()

        /** Meldet der Oberfläche, warum ein Auftrag nicht ging. */
        fun report(text: UiText) {
            problemFlow.value = text
        }

        fun problemShown(text: UiText) {
            problemFlow.compareAndSet(text, null)
        }

        private val sleepFlow = MutableStateFlow<Long?>(null)

        /** Ende des Sleep-Timers nach `SystemClock.elapsedRealtime`; null ohne Timer. */
        val sleepEndsAt: StateFlow<Long?> = sleepFlow.asStateFlow()

        /** Stellt den Sleep-Timer auf dem Hauptthread, null schaltet ihn aus. */
        fun sleepIn(minutes: Int?) {
            sleepAtEnd(false)
            if (minutes == null) service?.sleepTimer?.stop() else service?.sleepTimer?.start(minutes)
        }

        private val sleepAtEndFlow = MutableStateFlow(false)

        /** Ob nach dem laufenden Titel oder Kapitel angehalten wird. */
        val sleepAtEnd: StateFlow<Boolean> = sleepAtEndFlow.asStateFlow()

        /** Nach dem laufenden Titel anhalten statt nach einer Zeit, auf dem Hauptthread. */
        fun sleepAtEnd(on: Boolean) {
            if (on) service?.sleepTimer?.stop()
            if (sleepAtEndFlow.value == on) return
            sleepAtEndFlow.value = on && service != null
            service?.abLoop?.refresh()
        }

        /** Nach dem Platzieren eines Widgets, das ein größeres Cover zeigt. */
        fun refreshWidget() {
            service?.let { it.updateWidget(player ?: return) }
        }

        /** Die Oberfläche wurde geschlossen, auf dem Hauptthread aufrufen. */
        fun onAppClosed() {
            service?.closeUnlessPlaying()
        }
    }
}
