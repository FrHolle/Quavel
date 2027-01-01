package strawberrytag.android.tv

import android.Manifest
import android.annotation.SuppressLint
import android.app.ActivityManager
import android.app.AlertDialog
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.graphics.Color
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.text.InputType
import android.view.KeyEvent
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.view.inputmethod.EditorInfo
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import androidx.activity.ComponentActivity
import androidx.activity.OnBackPressedCallback
import androidx.annotation.OptIn
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.ui.platform.ComposeView
import androidx.core.content.ContextCompat
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.media3.common.C
import androidx.media3.common.Format
import androidx.media3.common.PlaybackException
import androidx.media3.common.Player
import androidx.media3.common.Tracks
import androidx.media3.common.util.UnstableApi
import androidx.media3.exoplayer.DecoderReuseEvaluation
import androidx.media3.exoplayer.ExoPlayer
import androidx.media3.exoplayer.analytics.AnalyticsListener
import androidx.media3.exoplayer.audio.AudioSink
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.launch
import strawberrytag.android.data.Song
import strawberrytag.android.playback.PlaybackService
import strawberrytag.android.playback.PlayerConnection
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.server.ServerCredentials
import strawberrytag.android.server.ServerLibrary
import strawberrytag.android.server.SubsonicClient
import java.time.LocalTime
import java.time.temporal.ChronoUnit

/**
 * Probe für den Fernseher: spielt Testtöne und ein Album vom eigenen Server über den vorhandenen [PlaybackService]
 * und protokolliert, was das Gerät daraus macht. Keine fertige Oberfläche, Texte nur auf Deutsch.
 */
@OptIn(UnstableApi::class)
class TvActivity : ComponentActivity() {
    private val player by lazy { PlayerConnection(this, lifecycleScope) }
    private lateinit var log: TextView
    private lateinit var now: TextView
    private lateinit var scroll: ScrollView
    private var watched: ExoPlayer? = null
    private val lines = ArrayDeque<String>()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        ServerAccess.init(this)
        setContentView(layout())
        style.value = SaverStyles.load(this)
        line(device())
        line(outputs())
        // Ab Android 13; ohne die Benachrichtigung endet die Wiedergabe beim Verlassen der App.
        if (Build.VERSION.SDK_INT >= 33) requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), 0)
        onBackPressedDispatcher.addCallback(this, saverBack)
        val filter = IntentFilter(Intent.ACTION_DREAMING_STARTED).apply { addAction(Intent.ACTION_DREAMING_STOPPED) }
        ContextCompat.registerReceiver(this, dreams, filter, ContextCompat.RECEIVER_NOT_EXPORTED)
        player.connect()
        lifecycleScope.launch {
            player.state.first { it.connected }
            (PlaybackService.player as? ExoPlayer)?.let { watched = it; it.addAnalyticsListener(watcher) }
            line("Player bereit")
        }
        lifecycleScope.launch {
            player.state.map { s ->
                val title = s.current?.let { "${it.title}  ${it.artist}".trim() } ?: "nichts geladen"
                "${if (s.isPlaying) "▶" else if (s.isBuffering) "…" else "❚❚"}  $title\n${time(s.positionMs)} / ${time(s.durationMs)}"
            }.distinctUntilChanged().collect { now.text = it }
        }
        lifecycleScope.launch {
            PlaybackService.problem.filterNotNull().collect {
                line("FEHLER: ${it.resolve(resources)}")
                PlaybackService.problemShown(it)
            }
        }
    }

    // --- Bildschirmschoner in der App ---

    private val style = MutableStateFlow(SaverStyles.all.first())
    private var saver: ComposeView? = null
    private val saverShown = MutableStateFlow(false)

    /** Ab Android 13 kommt „Zurück“ nicht mehr als Taste an. */
    private val saverBack = object : OnBackPressedCallback(false) {
        override fun handleOnBackPressed() = hideSaver()
    }
    private val idle = Runnable { if (player.state.value.isPlaying) showSaver() }

    private fun restartIdle() {
        window.decorView.removeCallbacks(idle)
        window.decorView.postDelayed(idle, IDLE_MS)
    }

    private fun showSaver() {
        if (saver != null) return
        line("Schoner in der App: ${style.value.key}")
        saverShown.value = true
        saverBack.isEnabled = true
        saver = ComposeView(this).apply {
            setContent {
                val state by player.state.collectAsState()
                val shown by style.collectAsState()
                // Läuft nichts mehr, darf das Gerät wieder selbst abschalten.
                LaunchedEffect(state.isPlaying) { keepScreenOn = state.isPlaying }
                MusicSaver(shown, SaverState(state.current?.title.orEmpty(), state.current?.artist.orEmpty(), state.isPlaying))
            }
            // Der Fokus bleibt sonst auf den verdeckten Knöpfen; Tasten fängt dispatchKeyEvent ab.
            addContentView(this, ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
        }
    }

    private fun hideSaver() {
        saver?.let { (it.parent as ViewGroup).removeView(it) }
        saver = null
        saverShown.value = false
        saverBack.isEnabled = false
    }

    /** Im Schoner: Links und Rechts wechseln die Art, Medientasten wirken wie sonst, alles andere beendet ihn. */
    @SuppressLint("RestrictedApi") // Falsche Meldung: Die Methode gehört öffentlich zu Activity.
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        restartIdle()
        if (saver == null || event.keyCode in MEDIA) return super.dispatchKeyEvent(event)
        if (event.action == KeyEvent.ACTION_UP) when (event.keyCode) {
            KeyEvent.KEYCODE_DPAD_LEFT -> changeStyle(-1)
            KeyEvent.KEYCODE_DPAD_RIGHT -> changeStyle(1)
            in VOLUME -> Unit
            else -> hideSaver()
        }
        return if (event.keyCode in VOLUME) super.dispatchKeyEvent(event) else true
    }

    private fun changeStyle(step: Int) {
        style.value = SaverStyles.next(style.value, step).also { SaverStyles.save(this, it) }
        line("Art: ${style.value.key}")
    }

    // --- Musik nur in der App und im Bildschirmschoner darüber ---

    private var leaving = false
    private var dreaming = false
    private var awayJob: Job? = null

    /** Der Schoner verdeckt die App wie jede andere; nur diese Meldungen des Systems unterscheiden ihn. */
    private val dreams = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            dreaming = intent.action == Intent.ACTION_DREAMING_STARTED
            line(if (dreaming) "Schoner des Systems an" else "Schoner des Systems aus")
            // Führt er nicht zurück in die App, endet auch die Musik.
            if (!dreaming && !lifecycle.currentState.isAtLeast(Lifecycle.State.STARTED)) pauseUnlessDreaming()
        }
    }

    /** Kommt beim Startbildschirm und beim Wechsel in andere Apps, nicht beim Schoner. */
    override fun onUserLeaveHint() {
        super.onUserLeaveHint()
        leaving = true
    }

    /** Die Meldung über den Schoner kommt manchmal erst nach [onStop]. */
    private fun pauseUnlessDreaming() {
        awayJob?.cancel()
        awayJob = lifecycleScope.launch {
            delay(DREAM_GRACE_MS)
            if (!dreaming) pauseAway()
        }
    }

    private fun pauseAway() {
        val player = PlaybackService.player ?: return
        if (!player.playWhenReady) return
        player.pause()
        line("App verlassen, Musik angehalten")
    }

    override fun onStart() {
        super.onStart()
        leaving = false
        awayJob?.cancel()
        line("App im Vordergrund")
        restartIdle()
    }

    override fun onStop() {
        super.onStop()
        line("App im Hintergrund")
        window.decorView.removeCallbacks(idle)
        hideSaver()
        when {
            isFinishing -> pauseAway()
            dreaming -> Unit
            leaving -> pauseAway()
            else -> pauseUnlessDreaming()
        }
    }

    override fun onDestroy() {
        unregisterReceiver(dreams)
        watched?.removeAnalyticsListener(watcher)
        player.release()
        if (isFinishing) PlaybackService.onAppClosed()
        super.onDestroy()
    }

    /** Ist die App vorn, kommen die Medientasten hier an und nicht bei der Medien-Sitzung. */
    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean {
        when (keyCode) {
            KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE, KeyEvent.KEYCODE_MEDIA_PLAY, KeyEvent.KEYCODE_MEDIA_PAUSE -> player.togglePlay()
            KeyEvent.KEYCODE_MEDIA_FAST_FORWARD, KeyEvent.KEYCODE_MEDIA_NEXT -> player.next()
            KeyEvent.KEYCODE_MEDIA_REWIND, KeyEvent.KEYCODE_MEDIA_PREVIOUS -> player.previous()
            else -> return super.onKeyDown(keyCode, event)
        }
        line("Taste ${KeyEvent.keyCodeToString(keyCode).removePrefix("KEYCODE_")}")
        return true
    }

    // --- Wiedergabe ---

    private fun playTones(tones: List<Tone>) = player.play(tones.map { it.toSong() })

    private fun playAlbum() {
        val client = ServerAccess.client() ?: return line("Noch kein Server eingerichtet")
        lifecycleScope.launch {
            try {
                val album = client.albums(0, 100).randomOrNull() ?: return@launch line("Der Server hat keine Alben")
                val songs = client.album(album.id).map(ServerAccess::toSong)
                line("Album: ${album.name}, ${songs.size} Titel", "Album vom Server, ${songs.size} Titel")
                player.play(songs)
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                line("FEHLER: ${ServerLibrary.message(e).resolve(resources)}")
            }
        }
    }

    private fun askServer() {
        fun field(label: String, type: Int) = EditText(this).apply {
            hint = label
            inputType = type
            setSingleLine()
            // Zugangsdaten nicht dem Ausfülldienst oder dem Lernen der Tastatur überlassen.
            importantForAutofill = View.IMPORTANT_FOR_AUTOFILL_NO
            imeOptions = imeOptions or EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING
        }
        val url = field("Adresse (https://…)", InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_URI)
        val user = field("Benutzer", InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS)
        val password = field("Passwort", InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_PASSWORD)
        val box = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(24), dp(8), dp(24), 0)
            listOf(url, user, password).forEach(::addView)
        }
        AlertDialog.Builder(this).setTitle("Eigener Server").setView(box)
            .setPositiveButton("Verbinden") { _, _ -> connect(url.text.toString(), user.text.toString().trim(), password.text.toString()) }
            .setNeutralButton("Zugang löschen") { _, _ -> ServerAccess.forget(); line("Serverzugang gelöscht") }
            .setNegativeButton("Abbrechen", null)
            .create()
            .apply { window?.addFlags(WindowManager.LayoutParams.FLAG_SECURE) }
            .show()
    }

    private fun connect(address: String, user: String, password: String) {
        val url = SubsonicClient.normalizeServerUrl(address) ?: return line("FEHLER: Adresse ungültig, nur https://")
        val credentials = ServerCredentials(url, user, password)
        if (!credentials.complete) return line("FEHLER: Angaben unvollständig")
        line("Verbinde …")
        lifecycleScope.launch {
            try {
                ServerAccess.save(credentials, SubsonicClient(credentials).verify())
                line("Verbunden: ${ServerAccess.sourceName()}", "Verbunden")
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                line("FEHLER: ${ServerLibrary.message(e).resolve(resources)}")
            }
        }
    }

    // --- Protokoll ---

    private val watcher = object : AnalyticsListener {
        override fun onAudioInputFormatChanged(eventTime: AnalyticsListener.EventTime, format: Format, decoderReuseEvaluation: DecoderReuseEvaluation?) =
            line("Datei: ${format.sampleMimeType?.substringAfter('/')} ${format.sampleRate} Hz, ${format.channelCount} Kanäle")

        override fun onAudioDecoderInitialized(eventTime: AnalyticsListener.EventTime, decoderName: String, initializedTimestampMs: Long, initializationDurationMs: Long) =
            line("Decoder: $decoderName")

        override fun onAudioTrackInitialized(eventTime: AnalyticsListener.EventTime, config: AudioSink.AudioTrackConfig) =
            line("Ausgabe: ${config.sampleRate} Hz, ${bits(config.encoding)}")

        /** Ohne Decoder meldet der Player keinen Fehler, er läuft stumm weiter. */
        override fun onTracksChanged(eventTime: AnalyticsListener.EventTime, tracks: Tracks) {
            if (!tracks.containsType(C.TRACK_TYPE_AUDIO) || tracks.isTypeSupported(C.TRACK_TYPE_AUDIO)) return
            val type = tracks.groups.first { it.type == C.TRACK_TYPE_AUDIO }.getTrackFormat(0).sampleMimeType?.substringAfter('/')
            line("FEHLER: kein Decoder für $type, der Titel bleibt stumm")
        }

        override fun onAudioUnderrun(eventTime: AnalyticsListener.EventTime, bufferSize: Int, bufferSizeMs: Long, elapsedSinceLastFeedMs: Long) =
            line("Aussetzer nach $elapsedSinceLastFeedMs ms")

        override fun onPlayerError(eventTime: AnalyticsListener.EventTime, error: PlaybackException) =
            line("FEHLER: ${error.errorCodeName}")

        override fun onIsPlayingChanged(eventTime: AnalyticsListener.EventTime, isPlaying: Boolean) =
            line(if (isPlaying) "läuft" else "hält (Zustand ${watched?.playbackState})")

        override fun onPositionDiscontinuity(eventTime: AnalyticsListener.EventTime, old: Player.PositionInfo, new: Player.PositionInfo, reason: Int) {
            if (old.mediaItemIndex == new.mediaItemIndex) return
            val title = "→ ${new.mediaItem?.mediaMetadata?.title}"
            line(title, if (ServerAccess.isServerUri(new.mediaItem?.localConfiguration?.uri)) "→ Titel vom Server" else title)
        }
    }

    private fun bits(encoding: Int) = when (encoding) {
        C.ENCODING_PCM_16BIT -> "16 Bit"
        C.ENCODING_PCM_24BIT -> "24 Bit"
        C.ENCODING_PCM_32BIT -> "32 Bit"
        C.ENCODING_PCM_FLOAT -> "32 Bit Gleitkomma"
        else -> "Kodierung $encoding"
    }

    /** [logged] geht ins Systemprotokoll: Was vom eigenen Server kommt, steht nur auf dem Bildschirm. */
    private fun line(text: String, logged: String = text) {
        android.util.Log.i("QuavelTvProbe", logged)
        lines += "${LocalTime.now().truncatedTo(ChronoUnit.SECONDS)}  $text"
        while (lines.size > 200) lines.removeFirst()
        log.text = lines.joinToString("\n")
        scroll.post { scroll.fullScroll(ScrollView.FOCUS_DOWN) }
    }

    private fun device(): String {
        val memory = ActivityManager.MemoryInfo().also { getSystemService(ActivityManager::class.java).getMemoryInfo(it) }
        return "${Build.MANUFACTURER} ${Build.MODEL}, Android ${Build.VERSION.RELEASE} (API ${Build.VERSION.SDK_INT}), " +
            "${memory.totalMem / (1024 * 1024)} MB RAM, ${Build.SUPPORTED_ABIS.joinToString()}"
    }

    private fun outputs(): String = getSystemService(AudioManager::class.java).getDevices(AudioManager.GET_DEVICES_OUTPUTS)
        .joinToString("\n", "Tonausgänge: ") { d ->
            val name = when (d.type) {
                AudioDeviceInfo.TYPE_HDMI, AudioDeviceInfo.TYPE_HDMI_ARC -> "HDMI"
                AudioDeviceInfo.TYPE_BLUETOOTH_A2DP -> "Bluetooth"
                AudioDeviceInfo.TYPE_BUILTIN_SPEAKER -> "Lautsprecher"
                else -> "Art ${d.type}"
            }
            "$name ${d.sampleRates.joinToString("/").ifEmpty { "Abtastraten nicht genannt" }}"
        }

    // --- Oberfläche ---

    private fun layout(): LinearLayout {
        now = TextView(this).apply { textSize = 20f; setTextColor(Color.WHITE); setPadding(0, 0, 0, dp(12)) }
        log = TextView(this).apply { textSize = 13f; setTextColor(Color.LTGRAY) }
        scroll = ScrollView(this).apply { addView(log); isFocusable = false }
        val buttons = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            button("Musikmuster (Analyzer)") { playTones(listOf(Tone("muster.opus", "Musikmuster"))) }
            button("Alle Testtöne") { playTones(TONES) }
            button("Nur 96 und 192 kHz") { playTones(TONES.filter { "96" in it.file || "192" in it.file }) }
            button("Lückenlos (ein Ton, 10 s)") { playTones(GAPLESS) }
            button("Server einrichten") { askServer() }
            button("Zufälliges Album") { playAlbum() }
            button("Analyzer wechseln") { changeStyle(1) }
            button("Bildschirmschoner") { showSaver() }
            button("Wiederholen umschalten") { player.cycleRepeat(); line("Wiederholen: ${listOf("aus", "Titel", "alle")[watched?.repeatMode ?: 0]}") }
            button("Wiedergabe/Pause") { player.togglePlay() }
            button("Nächster") { player.next() }
            getChildAt(0).requestFocus()
        }
        val right = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(24), 0, 0, 0)
            addView(now)
            addView(
                ComposeView(context).apply {
                    isFocusable = false
                    setContent {
                        val state by player.state.collectAsState()
                        val shown by style.collectAsState()
                        val covered by saverShown.collectAsState()
                        // Unter dem Schoner nicht doppelt rechnen.
                        if (!covered) AnalyzerPanel(shown, state.isPlaying)
                    }
                },
                LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(180)),
            )
            addView(scroll, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))
        }
        return LinearLayout(this).apply {
            setPadding(dp(48), dp(27), dp(48), dp(27))
            addView(ScrollView(context).apply { addView(buttons); isFocusable = false }, LinearLayout.LayoutParams(dp(280), ViewGroup.LayoutParams.MATCH_PARENT))
            addView(right, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1f))
        }
    }

    private fun LinearLayout.button(text: String, action: () -> Unit) = addView(
        Button(context).apply {
            this.text = text
            isAllCaps = false
            setOnClickListener { action() }
            // Auch in der Probe muss zu sehen sein, wo man steht.
            setOnFocusChangeListener { view, focused -> view.alpha = if (focused) 1f else 0.55f }
            alpha = 0.55f
        },
        LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT),
    )

    private fun dp(value: Int) = (value * resources.displayMetrics.density).toInt()

    private fun time(ms: Long) = "%d:%02d".format(ms / 60_000, ms / 1000 % 60)

    private class Tone(val file: String, val title: String) {
        fun toSong() = Song(
            id = -1L - file.hashCode().toUInt().toLong(), uri = Uri.parse("asset:///probe/$file"), title = title, artist = "", album = "Testtöne",
            albumArtist = "", albumId = -1, genre = "", composer = "", track = 0, disc = 0, year = 0, durationMs = 0,
            displayName = file, relativePath = "", mimeType = "", bitrate = 0, dateAdded = 0,
        )
    }

    private companion object {
        /** Kürzer als der Schoner des Geräts, der meist nach einigen Minuten kommt. */
        const val IDLE_MS = 60_000L
        const val DREAM_GRACE_MS = 2_000L
        val MEDIA = setOf(
            KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE, KeyEvent.KEYCODE_MEDIA_PLAY, KeyEvent.KEYCODE_MEDIA_PAUSE, KeyEvent.KEYCODE_MEDIA_STOP,
            KeyEvent.KEYCODE_MEDIA_FAST_FORWARD, KeyEvent.KEYCODE_MEDIA_NEXT, KeyEvent.KEYCODE_MEDIA_REWIND, KeyEvent.KEYCODE_MEDIA_PREVIOUS,
        )
        val VOLUME = setOf(KeyEvent.KEYCODE_VOLUME_UP, KeyEvent.KEYCODE_VOLUME_DOWN, KeyEvent.KEYCODE_VOLUME_MUTE)

        val TONES = listOf(
            Tone("flac-44-16.flac", "FLAC 44,1 kHz, 16 Bit"),
            Tone("flac-48-24.flac", "FLAC 48 kHz, 24 Bit"),
            Tone("flac-96-24.flac", "FLAC 96 kHz, 24 Bit"),
            Tone("flac-192-24.flac", "FLAC 192 kHz, 24 Bit"),
            Tone("opus.opus", "Opus"),
            Tone("vorbis.ogg", "Vorbis"),
            Tone("aac.m4a", "AAC"),
            Tone("mp3.mp3", "MP3"),
            Tone("alac-44-16.m4a", "ALAC 44,1 kHz, 16 Bit"),
            Tone("alac-96-24.m4a", "ALAC 96 kHz, 24 Bit"),
        )
        val GAPLESS = listOf(Tone("luecke-1.flac", "Lückenlos, Teil 1"), Tone("luecke-2.flac", "Lückenlos, Teil 2"))
    }
}
