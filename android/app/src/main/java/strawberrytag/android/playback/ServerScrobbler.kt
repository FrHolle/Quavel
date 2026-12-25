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
 * die tatsächlich gespielte Zeit, Springen zählt nicht mit. Was sich nicht senden ließ, wird später erneut versucht.
 */
class ServerScrobbler(
    private val player: Player,
    private val scope: CoroutineScope,
    /** Rücksprung einer A-B-Schleife: keine Pause, sonst zählten kurze Schleifen nie eine volle Sekunde. */
    private val loopJumping: () -> Boolean = { false },
) : Player.Listener {

    private data class Pending(val id: String, val timeMs: Long)

    private var trackId: String? = null
    private var durationMs = 0L
    private var startedMs = 0L
    private var listenedMs = 0L
    private var submitted = false
    private var ticker: Job? = null

    /** Nicht gesendete Meldungen, nur im Speicher und höchstens [MAX_PENDING]. */
    private val pending = ArrayDeque<Pending>()
    private val sendLock = Mutex()

    fun attach() {
        player.addListener(this)
        enter(player.currentMediaItem)
        if (player.isPlaying) startTicker()
    }

    fun detach() {
        ticker?.cancel()
        player.removeListener(this)
    }

    override fun onMediaItemTransition(mediaItem: MediaItem?, reason: Int) = enter(mediaItem)

    override fun onIsPlayingChanged(isPlaying: Boolean) {
        if (!isPlaying) {
            if (!loopJumping()) ticker?.cancel()
        } else if (ticker?.isActive != true) startTicker()
    }

    private fun enter(item: MediaItem?) {
        val uri = item?.localConfiguration?.uri
        trackId = uri?.let(ServerAccess::trackId)
        durationMs = item?.mediaMetadata?.extras?.getLong(strawberrytag.android.resume.ResumeTracker.EXTRA_DURATION_MS) ?: 0
        startedMs = System.currentTimeMillis()
        listenedMs = 0
        submitted = false
        val id = trackId ?: return
        if (!ServerAccess.scrobble) return
        send { it.scrobble(id, startedMs, submission = false) }
    }

    private fun startTicker() {
        ticker?.cancel()
        if (trackId == null) return
        ticker = scope.launch {
            while (isActive) {
                delay(TICK_MS)
                if (!player.isPlaying) continue
                listenedMs += TICK_MS
                val duration = durationMs.takeIf { it > 0 } ?: player.duration.coerceAtLeast(0)
                if (!submitted && shouldSubmit(duration, listenedMs)) {
                    submitted = true
                    val id = trackId ?: break
                    if (ServerAccess.scrobble) queue(Pending(id, startedMs))
                }
            }
        }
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
        val client = ServerAccess.client() ?: return@withLock
        while (true) {
            val next = synchronized(pending) { pending.firstOrNull() } ?: break
            val ok = runCatching { client.scrobble(next.id, next.timeMs, submission = true) }.isSuccess
            if (!ok) break
            synchronized(pending) { pending.removeFirstOrNull() }
        }
    }

    private fun send(block: suspend (strawberrytag.android.server.SubsonicClient) -> Unit) {
        val client = ServerAccess.client() ?: return
        scope.launch(Dispatchers.IO) { runCatching { block(client) } }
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
