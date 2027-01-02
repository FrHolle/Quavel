package strawberrytag.android.server.sync

import android.annotation.SuppressLint
import android.content.Context
import android.util.AtomicFile
import android.util.Log
import java.io.File
import java.security.MessageDigest
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.drop
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.data.Song
import strawberrytag.android.resume.AppResume
import strawberrytag.android.resume.AppWorks
import strawberrytag.android.resume.ResumeRecord
import strawberrytag.android.resume.WorkInfo
import strawberrytag.android.resume.WorkInput
import strawberrytag.android.resume.WorkKey
import strawberrytag.android.resume.toWorkInput
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.server.ServerLibrary
import strawberrytag.android.server.ServerTrack
import strawberrytag.android.server.SubsonicClient
import strawberrytag.android.server.SubsonicException

/**
 * Abgleich mit dem eigenen Server, je Inhalt ein Schalter, ab Werk aus. Gilt nur für Titel vom Server.
 * Der Sync-Ordner läuft unabhängig davon; gemeinsam haben beide nur den Speicher der Hörpositionen, dort gilt die spätere Hörzeit.
 */
@SuppressLint("StaticFieldLeak") // Nur der Anwendungs-Kontext.
object ServerSync {
    /** Was das Einschalten eines Inhalts ändern würde. */
    data class Preview(val content: ServerContent, val take: Int = 0, val send: Int = 0)

    data class Status(val active: Set<ServerContent> = emptySet(), val error: UiText? = null, val lastMs: Long = 0)

    /** Ein Server mit seinem Stand; beide gehören zusammen, auch wenn inzwischen ein anderer eingerichtet wird. */
    internal class Connection(val client: SubsonicClient, val state: ServerSyncState)

    private const val TAG = "ServerSync"
    private const val FILE = "server_abgleich_"
    private const val SOON_MS = 5_000L
    private const val MINUTE_MS = 60_000L
    private const val MAX_RETRY_MS = 30 * MINUTE_MS

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val mutex = Mutex()
    private lateinit var app: Context
    private var started = false

    @Volatile private var connection: Connection? = null
    private val _status = MutableStateFlow(Status())
    val status: StateFlow<Status> = _status.asStateFlow()

    private var job: Job? = null
    private var dueMs = Long.MAX_VALUE
    private var retryMs = MINUTE_MS

    @Synchronized fun start(context: Context) {
        if (started) return
        started = true
        app = context.applicationContext
        ServerAccess.init(app)
        scope.launch {
            connect()
            scope.launch { ServerAccess.changes.drop(1).collect { connect(); deleteForgotten(); syncSoon() } }
            val store = AppResume.store(app)
            scope.launch { store.committed.collect { if (isActive(ServerContent.Positions)) schedule(SOON_MS) } }
            // Auch während langer Wiedergabe, aber höchstens jede Minute.
            scope.launch { store.changes.drop(1).collect { if (isActive(ServerContent.Positions)) schedule(MINUTE_MS) } }
            // Läuft schon etwas, wenn sich die Schalter ändern, kommen die Angaben dazu nach.
            scope.launch { _status.map { it.active }.distinctUntilChanged().collect { playingId?.let { loadTrack(it) } } }
            syncSoon()
        }
    }

    private fun connect() {
        val credentials = ServerAccess.credentials()
        connection = ServerAccess.client()?.let { client ->
            val key = MessageDigest.getInstance("SHA-256").digest("${credentials.url}\n${credentials.user.lowercase()}".toByteArray()).take(8).joinToString("") { "%02x".format(it) }
            val file = AtomicFile(File(app.filesDir, "$FILE$key.json"))
            val text = runCatching { if (file.baseFile.exists()) String(file.readFully(), Charsets.UTF_8) else null }.getOrNull()
            Connection(client, ServerSyncState(text) { write(file, it) })
        }
        _status.value = Status(connection?.state?.active().orEmpty())
    }

    /** Nach „Zugangsdaten löschen“ bleibt nichts zurück. */
    private fun deleteForgotten() {
        if (!ServerAccess.credentials().complete) app.filesDir.listFiles { f -> f.name.startsWith(FILE) }?.forEach { it.delete() }
    }

    private fun write(file: AtomicFile, text: String): Unit = synchronized(file) {
        val out = try { file.startWrite() } catch (e: Exception) { Log.w(TAG, "Stand nicht schreibbar", e); return@synchronized }
        try {
            out.write(text.toByteArray(Charsets.UTF_8))
            file.finishWrite(out)
        } catch (e: Exception) {
            file.failWrite(out)
            Log.w(TAG, "Stand nicht schreibbar", e)
        }
    }

    internal fun connection(): Connection? = connection

    fun isActive(content: ServerContent): Boolean = content in _status.value.active

    /** Beim Öffnen der App und nach Änderungen. */
    fun syncSoon() {
        if (_status.value.active.isNotEmpty()) schedule(0)
    }

    /** Spätestens in [delayMs]; ein früher geplanter Lauf bleibt. */
    @Synchronized private fun schedule(delayMs: Long) {
        val due = System.currentTimeMillis() + delayMs
        if (job?.isActive == true && dueMs <= due) return
        job?.cancel()
        dueMs = due
        job = scope.launch {
            delay(delayMs)
            // Ab hier zählt eine neue Änderung für den nächsten Lauf.
            synchronized(this@ServerSync) { dueMs = Long.MAX_VALUE; job = null }
            run()
        }
    }

    private suspend fun run() {
        val c = connection ?: return
        val error = mutex.withLock { attempt {
            if (ServerContent.Ratings in c.state.active()) syncRatings(c)
            if (ServerContent.Positions in c.state.active()) syncPositions(c)
        } }
        if (connection !== c) return
        _status.update { it.copy(error = error, lastMs = if (error == null) System.currentTimeMillis() else it.lastMs) }
        if (error == null) retryMs = MINUTE_MS else {
            schedule(retryMs)
            retryMs = (retryMs * 2).coerceAtMost(MAX_RETRY_MS)
        }
    }

    private suspend fun attempt(block: suspend () -> Unit): UiText? = try {
        block()
        null
    } catch (e: CancellationException) {
        throw e
    } catch (e: Exception) {
        ServerLibrary.message(e)
    }

    /** Liest nur. Wirft eine Ausnahme mit Meldung, wenn der Server den Inhalt nicht kennt oder nicht antwortet. */
    suspend fun preview(content: ServerContent): Preview = withContext(Dispatchers.IO) {
        val c = connection ?: throw SubsonicException(R.string.server_disabled)
        try {
            when (content) {
                ServerContent.Positions -> positionPlan(c).let { Preview(content, it.take.size, it.put.size) }
                ServerContent.Ratings -> { c.client.checkRatings(); Preview(content, send = c.state.ratings().size) }
                else -> Preview(content)
            }
        } catch (e: SubsonicException) {
            // Unbekannte Abfragen beantworten Server verschieden: 404, 501 oder ein allgemeiner Fehler.
            throw if (e.code in listOf(0, 30, 70, 404, 410, 501)) SubsonicException(R.string.server_sync_unsupported, e.code) else e
        }
    }

    /** Nach der Vorschau bestätigt. */
    suspend fun confirm(content: ServerContent) = withContext(Dispatchers.IO) {
        val c = connection ?: return@withContext
        if (content == ServerContent.Positions) backupPositions()
        c.state.setActive(content, true)
        _status.update { it.copy(active = c.state.active()) }
        schedule(0)
    }

    fun turnOff(content: ServerContent) {
        val c = connection ?: return
        c.state.setActive(content, false)
        _status.update { it.copy(active = c.state.active(), error = null) }
    }

    // --- Hörpositionen ---

    private fun backupPositions() {
        runCatching {
            val file = File(app.filesDir, "hoerpositionen.json")
            AppResume.store(app).flush()
            if (file.exists()) file.copyTo(File(app.filesDir, "hoerpositionen.vor-server.json"), overwrite = true)
        }.onFailure { Log.w(TAG, "Sicherung nicht möglich", it) }
    }

    internal fun inputOf(track: ServerTrack): WorkInput = ServerAccess.toSong(track).let { s: Song -> s.toWorkInput(s.isPodcast, s.isAudiobook) }

    private fun resolve(track: ServerTrack): WorkInfo? = AppWorks.resolver.value.resolve(inputOf(track))

    private suspend fun positionPlan(c: Connection): PositionPlan {
        val bookmarks = c.client.bookmarks()
        return PositionPlan.of(
            bookmarks, AppResume.store(app).records(), c.state.sent(), System.currentTimeMillis(), ::resolve,
            trackId = { r -> c.state.trackId(r.track) ?: r.trackAlt.takeIf { it.isNotEmpty() }?.let(c.state::trackId) },
        )
    }

    private suspend fun syncPositions(c: Connection) {
        val plan = positionPlan(c)
        val store = AppResume.store(app)
        val sent = HashMap<String, Long>()
        try {
            plan.take.forEach { if (store.applyRemote(it)) sent[it.work] = ResumeRecord.clockMs(it.t) }
            plan.put.forEach { put ->
                val heard = ResumeRecord.clockMs(put.record.t)
                c.client.setBookmark(put.trackId, put.record.posMs, BookmarkComment.of(heard, put.record.posMs))
                sent[put.record.work] = heard
            }
            // Erst nach dem Anlegen, damit bei einem Abbruch eher eines zu viel als keines bleibt.
            plan.delete.forEach { c.client.deleteBookmark(it) }
        } finally {
            c.state.setSent(sent)
        }
    }

    /** Ein Titel vom Server läuft: Seine ID wird für das Lesezeichen gebraucht, der Eintrag der Hörposition kennt nur Schlüssel. */
    fun playing(trackId: String, input: WorkInput) {
        playingId = trackId
        scope.launch { loadTrack(trackId) }
        val c = connection ?: return
        if (isActive(ServerContent.Positions)) scope.launch { c.state.rememberTrack(listOf(WorkKey.songKey(input), WorkKey.metaKey(input)).distinct(), trackId) }
    }

    // --- Sterne und Zähler ---

    /** Angaben des Servers zum laufenden Titel; [stars] mit der eigenen, noch nicht gesendeten Bewertung. */
    data class TrackInfo(val id: String, val stars: Int, val playCount: Int, val playedMs: Long)

    private val _track = MutableStateFlow<TrackInfo?>(null)
    val track: StateFlow<TrackInfo?> = _track.asStateFlow()

    @Volatile private var playingId: String? = null

    private suspend fun loadTrack(id: String) {
        val c = connection ?: return
        if (!isActive(ServerContent.Ratings) && !ServerAccess.scrobble) return
        val song = runCatching { c.client.song(id) }.getOrNull()
        // Ohne Antwort keine Sterne: Ein leerer Stern sähe aus wie „nicht bewertet“.
        if (song == null || connection !== c || playingId != id) return
        _track.value = TrackInfo(id, c.state.ratings()[id] ?: song.userRating, song.playCount, song.playedMs)
    }

    fun rate(id: String, stars: Int) {
        val c = connection ?: return
        if (!isActive(ServerContent.Ratings)) return
        _track.update { if (it?.id == id) it.copy(stars = stars) else it }
        scope.launch {
            c.state.setRating(id, stars)
            schedule(SOON_MS)
        }
    }

    private suspend fun syncRatings(c: Connection) {
        c.state.ratings().forEach { (id, stars) ->
            try {
                c.client.setRating(id, stars)
            } catch (e: SubsonicException) {
                // Den Titel gibt es auf dem Server nicht mehr.
                if (e.code != 70) throw e
            }
            c.state.ratingSent(id, stars)
        }
    }
}
