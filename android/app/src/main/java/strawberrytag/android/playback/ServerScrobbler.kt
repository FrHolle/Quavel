package strawberrytag.android.playback

import androidx.media3.common.MediaItem
import androidx.media3.common.Player
import java.net.ConnectException
import java.net.UnknownHostException
import javax.net.ssl.SSLHandshakeException
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.server.SubsonicException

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
    /** Sendet eine Meldung (ID, Zeit, gehört). */
    private val report: suspend (String, Long, Boolean) -> Delivery = { id, timeMs, submission ->
        val client = ServerAccess.client()
        if (client == null) Delivery.NotSent else try {
            client.scrobble(id, timeMs, submission)
            Delivery.Done
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            deliveryAfter(e)
        }
    },
    /** Server und Benutzer, zu denen die IDs gehören. */
    private val account: () -> String = { ServerAccess.credentials().let { "${it.url}\n${it.user}" } },
    /** Ob der Server die Meldung (ID, Zeit) schon gezählt hat; null, wenn er gerade nicht zu erreichen ist. */
    private val counted: suspend (String, Long) -> Boolean? = { id, timeMs ->
        try {
            ServerAccess.client()?.song(id).let { wasCounted(it?.playedMs ?: 0, timeMs) }
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            null
        }
    },
) : Player.Listener {

    /** Ausgang einer Meldung. Bei [Unclear] kann der Server sie gezählt haben, nur die Antwort fehlt. */
    enum class Delivery { Done, NotSent, Unclear }

    private data class Pending(val id: String, val timeMs: Long, val account: String, val unclear: Boolean = false)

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
        if (enabled()) queue(Pending(id, startedMs, account()))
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
            if (next.account != account()) {
                // Die ID gehört zu einem anderen Server.
                synchronized(pending) { pending.remove(next) }
                continue
            }
            // Server zählen jede Meldung, auch eine doppelte. Deshalb erst nachsehen.
            val done = next.unclear && (counted(next.id, next.timeMs) ?: break)
            val result = if (done) Delivery.Done else report(next.id, next.timeMs, true)
            synchronized(pending) {
                // Inzwischen kann der älteste Eintrag wegen der Obergrenze weggefallen sein.
                if (pending.firstOrNull() == next) {
                    if (result == Delivery.Done) pending.removeFirst()
                    else if (result == Delivery.Unclear) pending[0] = next.copy(unclear = true)
                }
            }
            if (result != Delivery.Done) break
        }
    }

    companion object {
        private const val TICK_MS = 1_000L
        private const val MAX_PENDING = 200
        const val MIN_LENGTH_MS = 30_000L
        const val MAX_NEEDED_MS = 240_000L

        private const val SAME_TIME_MS = 2_000L

        internal fun deliveryAfter(e: Exception): Delivery = when {
            // Vom Server abgelehnt, etwa weil es den Titel nicht mehr gibt: nicht ewig wiederholen, das hielte auch die übrigen auf.
            e is SubsonicException && e.code in 0..99 && !e.affectsAll -> Delivery.Done
            e is SubsonicException && e.code in 0 until 500 -> Delivery.NotSent
            e is UnknownHostException || e is ConnectException || e is SSLHandshakeException -> Delivery.NotSent
            else -> Delivery.Unclear
        }

        /** Nennt der Server keine Zeit ([playedMs] 0), gilt die Meldung als gezählt: lieber eine zu wenig als eine doppelt. */
        internal fun wasCounted(playedMs: Long, timeMs: Long): Boolean = playedMs == 0L || playedMs >= timeMs - SAME_TIME_MS

        /** Ob genug gehört wurde: Titel ab 30 s, gehört zur Hälfte oder 4 Minuten. */
        fun shouldSubmit(durationMs: Long, listenedMs: Long): Boolean {
            if (durationMs < MIN_LENGTH_MS) return false
            return listenedMs >= minOf(durationMs / 2, MAX_NEEDED_MS)
        }
    }
}
