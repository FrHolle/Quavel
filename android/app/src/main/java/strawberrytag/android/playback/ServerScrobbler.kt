package strawberrytag.android.playback

import androidx.media3.common.MediaItem
import androidx.media3.common.Player
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import strawberrytag.android.server.ServerAccess

/**
 * Meldet Titel vom eigenen Server als gehört (Subsonic `scrobble`), wenn das in den Einstellungen eingeschaltet ist.
 * Regel wie bei Last.fm und am Desktop: mindestens 30 Sekunden lang, gehört zur Hälfte oder 4 Minuten. Gezählt wird
 * der tatsächlich gespielte Teil des Titels, unabhängig von der Geschwindigkeit; Springen zählt nicht mit. Was sich nicht senden ließ, wird später erneut versucht.
 */
class ServerScrobbler(
    private val player: Player,
    private val scope: CoroutineScope,
    /** Rücksprung einer A-B-Schleife: keine Pause, sonst zählten kurze Schleifen nie eine volle Sekunde. */
    private val loopJumping: () -> Boolean = { false },
    private val trackIdOf: (MediaItem) -> String? = { it.localConfiguration?.uri?.let(ServerAccess::trackId) },
    private val enabled: () -> Boolean = { ServerAccess.scrobble },
    /** Sendet eine Meldung (ID, Zeit, gehört) und gibt zurück, ob das geklappt hat. */
    private val report: suspend (String, Long, Boolean) -> Boolean = { id, timeMs, submission ->
        ServerAccess.client()?.let { client -> runCatching { client.scrobble(id, timeMs, submission) }.isSuccess } ?: false
    },
) : Player.Listener {

    private data class Pending(val id: String, val timeMs: Long)

    private var trackId: String? = null
    private var durationMs = 0L
    private var startedMs = 0L
    private var listenedMs = 0.0
    private var submitted = false
    private var ticker: Job? = null

    /** Nicht gesendete Meldungen, nur im Speicher und höchstens [MAX_PENDING]. */
    private val pending = ArrayDeque<Pending>()
    private val sendLock = Mutex()

    fun attach() {
        player.addListener(this)
        enter(player.currentMediaItem)
    }

    fun detach() {
        ticker?.cancel()
        player.removeListener(this)
    }

    override fun onMediaItemTransition(mediaItem: MediaItem?, reason: Int) = enter(mediaItem)

    override fun onIsPlayingChanged(isPlaying: Boolean) {
        if (!isPlaying) {
            if (!loopJumping()) ticker?.cancel()
        } else startTicker()
    }

    private fun enter(item: MediaItem?) {
        trackId = item?.let(trackIdOf)
        durationMs = item?.mediaMetadata?.extras?.getLong(strawberrytag.android.resume.ResumeTracker.EXTRA_DURATION_MS) ?: 0
        startedMs = System.currentTimeMillis()
        listenedMs = 0.0
        submitted = false
        val id = trackId
        if (id == null) {
            ticker?.cancel()
            return
        }
        // Bei lückenlosem Übergang von einem lokalen Titel spielt der Player schon und meldet das nicht noch einmal.
        if (player.isPlaying) startTicker()
        if (!enabled()) return
        val timeMs = startedMs
        scope.launch(Dispatchers.IO) { report(id, timeMs, false) }
    }

    /** Ob die gespielte Zeit gerade gezählt wird. */
    internal val isCounting: Boolean get() = ticker?.isActive == true

    private fun startTicker() {
        if (trackId == null || isCounting) return
        ticker = scope.launch {
            while (isActive) {
                delay(TICK_MS)
                if (player.isPlaying) count()
            }
        }
    }

    /** Eine weitere Sekunde gespielt. */
    internal fun count() {
        listenedMs += TICK_MS * player.playbackParameters.speed.toDouble()
        val duration = durationMs.takeIf { it > 0 } ?: player.duration.coerceAtLeast(0)
        if (submitted || !shouldSubmit(duration, listenedMs.toLong())) return
        submitted = true
        val id = trackId ?: return
        if (enabled()) queue(Pending(id, startedMs))
    }

    private fun queue(p: Pending) {
        synchronized(pending) {
            pending.addLast(p)
            while (pending.size > MAX_PENDING) pending.removeFirst()
        }
        scope.launch(Dispatchers.IO) { flush() }
    }

    /** Sendet die gemerkten Meldungen der Reihe nach; bricht beim ersten Fehler ab und versucht es beim nächsten Mal. */
    private suspend fun flush() = sendLock.withLock {
        while (true) {
            val next = synchronized(pending) { pending.firstOrNull() } ?: break
            if (!report(next.id, next.timeMs, true)) break
            synchronized(pending) { pending.removeFirstOrNull() }
        }
    }

    companion object {
        private const val TICK_MS = 1_000L
        private const val MAX_PENDING = 200
        const val MIN_LENGTH_MS = 30_000L
        const val MAX_NEEDED_MS = 240_000L

        /** Ob genug gehört wurde: Titel ab 30 s, gehört zur Hälfte oder 4 Minuten. */
        fun shouldSubmit(durationMs: Long, listenedMs: Long): Boolean {
            if (durationMs < MIN_LENGTH_MS) return false
            return listenedMs >= minOf(durationMs / 2, MAX_NEEDED_MS)
        }
    }
}
