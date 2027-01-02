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
import strawberrytag.android.server.ServerPlaylist
import strawberrytag.android.server.ServerQueue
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
    data class Preview(val content: ServerContent, /** Vom Server, bei Playlists alle. */ val take: Int = 0, /** An den Server, bei Playlists die nur lesbaren. */ val send: Int = 0)

    data class Status(val active: Set<ServerContent> = emptySet(), val error: UiText? = null, val lastMs: Long = 0, /** Titel der Warteschlange, die der Server nicht kennt. */ val skipped: Int = 0)

    /** Ein Server mit seinem Stand; beide gehören zusammen, auch wenn inzwischen ein anderer eingerichtet wird. */
    internal class Connection(val client: SubsonicClient, val state: ServerSyncState) {
        private var indexed: Boolean? = null

        suspend fun indexedQueue(): Boolean = indexed ?: client.hasIndexedQueue().also { indexed = it }
    }

    private const val TAG = "ServerSync"
    private const val FILE = "server_abgleich_"
    private const val SOON_MS = 5_000L
    private const val MINUTE_MS = 60_000L
    private const val MAX_RETRY_MS = 30 * MINUTE_MS

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val mutex = Mutex()

    /** Eingaben der Reihe nach speichern, nicht auf dem Hauptthread. */
    private val writer = Dispatchers.IO.limitedParallelism(1)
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
        _queueOffer.value = null
        _deletedPlaylists.value = connection?.state?.deletedPlaylists().orEmpty()
        pendingQueue = null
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
        if (_status.value.active.isEmpty()) return
        lookForQueue = true
        schedule(0)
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
            each(listOf(ServerContent.Ratings, ServerContent.Positions, ServerContent.Playlists, ServerContent.Queue)) {
                if (it in c.state.active()) when (it) {
                    ServerContent.Ratings -> syncRatings(c)
                    ServerContent.Positions -> syncPositions(c)
                    ServerContent.Playlists -> syncPlaylists(c)
                    ServerContent.Queue -> syncQueue(c)
                }
            }
        } }
        if (connection !== c) return
        _status.update { it.copy(error = error, lastMs = if (error == null) System.currentTimeMillis() else it.lastMs) }
        if (error == null) retryMs = MINUTE_MS else {
            schedule(retryMs)
            retryMs = (retryMs * 2).coerceAtMost(MAX_RETRY_MS)
        }
    }

    /** Ein Fehler bei einem Eintrag hält die übrigen nicht auf, außer er beträfe auch sie. Der erste wird am Ende geworfen. */
    internal suspend fun <T> each(items: Collection<T>, action: suspend (T) -> Unit) {
        var first: SubsonicException? = null
        items.forEach {
            try {
                action(it)
            } catch (e: SubsonicException) {
                if (e.affectsAll) throw e
                if (first == null) first = e
            }
        }
        first?.let { throw it }
    }

    /** Den Titel gibt es auf dem Server nicht mehr: erledigt, nicht ewig wiederholen. */
    private suspend fun unlessGone(action: suspend () -> Unit) {
        try {
            action()
        } catch (e: SubsonicException) {
            if (e.code != 70) throw e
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
                ServerContent.Queue -> Preview(content, c.client.queue(c.indexedQueue())?.tracks?.size ?: 0)
                ServerContent.Playlists -> c.client.playlists().let { lists -> Preview(content, lists.size, lists.count { it.readOnly }) }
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
            each(plan.put) { put ->
                val heard = ResumeRecord.clockMs(put.record.t)
                unlessGone { c.client.setBookmark(put.trackId, put.record.posMs, BookmarkComment.of(heard, put.record.posMs)) }
                sent[put.record.work] = heard
            }
            // Erst nach dem Anlegen, damit bei einem Abbruch eher eines zu viel als keines bleibt.
            each(plan.delete) { unlessGone { c.client.deleteBookmark(it) } }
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
        scope.launch(writer) {
            c.state.setRating(id, stars)
            schedule(SOON_MS)
        }
    }

    private suspend fun syncRatings(c: Connection) {
        each(c.state.ratings().entries) { (id, stars) ->
            unlessGone { c.client.setRating(id, stars) }
            c.state.ratingSent(id, stars)
        }
    }

    // --- Warteschlange ---

    private val _queueOffer = MutableStateFlow<ServerQueue?>(null)

    /** Warteschlange eines anderen Geräts zum Weiterhören; übernommen wird sie nur auf Wunsch. */
    val queueOffer: StateFlow<ServerQueue?> = _queueOffer.asStateFlow()

    @Volatile private var pendingQueue: QueueSnapshot? = null
    @Volatile private var lookForQueue = false

    /** Beim Pausieren, beim Titelwechsel und, mit [now], beim Beenden. */
    fun queueChanged(snapshot: QueueSnapshot, now: Boolean = false) {
        if (!isActive(ServerContent.Queue)) return
        pendingQueue = snapshot
        _status.update { it.copy(skipped = snapshot.skipped) }
        schedule(if (now) 0 else SOON_MS)
    }

    private suspend fun syncQueue(c: Connection) {
        val mine = pendingQueue
        if (mine == null && !lookForQueue) return
        val late = mine != null && System.currentTimeMillis() - mine.timeMs > MINUTE_MS
        if (mine == null || late) {
            val theirs = c.client.queue(c.indexedQueue())
            lookForQueue = false
            val foreign = theirs != null && theirs.changedMs != c.state.queueSeenMs() &&
                QueueSnapshot.signature(theirs.tracks.map { it.id }, theirs.tracks[theirs.index].id, theirs.positionMs) != c.state.queueSent()
            if (connection === c) _queueOffer.value = theirs?.takeIf { foreign }
            // Eine lange nicht gesendete eigene überschreibt keine inzwischen neuere.
            if (mine != null && foreign && theirs.changedMs > mine.timeMs) {
                if (pendingQueue === mine) pendingQueue = null
                return
            }
        }
        if (mine == null) return
        c.client.saveQueue(mine.ids, mine.index, mine.positionMs, c.indexedQueue())
        c.state.setQueueSent(mine.signature)
        if (pendingQueue === mine) pendingQueue = null
        if (connection === c) _queueOffer.value = null
    }

    /** Angenommen oder abgelehnt: dieselbe Fassung nicht noch einmal anbieten. */
    fun queueAnswered(queue: ServerQueue) {
        _queueOffer.value = null
        val c = connection ?: return
        scope.launch { c.state.setQueueSeen(queue.changedMs) }
    }

    /** Ob das Hörwerk an der laufenden Stelle auf diesem Gerät später gehört wurde als die angebotene Warteschlange. */
    fun heardLaterHere(queue: ServerQueue): Boolean {
        val work = resolve(queue.tracks[queue.index]) ?: return false
        val record = AppResume.store(app).find(work.work, work.workAlt) ?: return false
        return record.isInProgress && ResumeRecord.clockMs(record.t) > queue.changedMs
    }

    // --- Playlists ---

    private val _deletedPlaylists = MutableStateFlow<List<PlaylistCopy>>(emptyList())

    /** Auf dem Server gelöschte Playlists, die hier noch 30 Tage wiederherstellbar sind. */
    val deletedPlaylists: StateFlow<List<PlaylistCopy>> = _deletedPlaylists.asStateFlow()

    private fun showDeleted(c: Connection) {
        if (connection === c) _deletedPlaylists.value = c.state.deletedPlaylists()
    }

    /** Nach jeder vollständig gelesenen Liste der Playlists. */
    suspend fun playlistsSeen(lists: List<ServerPlaylist>) = withContext(Dispatchers.IO) {
        val c = connection ?: return@withContext
        if (!isActive(ServerContent.Playlists)) return@withContext
        c.state.playlistsSeen(lists.mapTo(HashSet()) { it.id }, System.currentTimeMillis())
        showDeleted(c)
    }

    /** [editable] nur, wenn alle Einträge bekannt sind; sonst träfe eine Änderung die falschen. */
    class OpenedPlaylist(val tracks: List<ServerTrack>, val editable: Boolean)

    /** Titel einer Playlist samt eigener, noch nicht gesendeter Änderungen. */
    suspend fun openPlaylist(playlist: ServerPlaylist): OpenedPlaylist = withContext(Dispatchers.IO) {
        val c = connection ?: throw SubsonicException(R.string.server_disabled)
        val content = c.client.playlistContent(playlist.id)
        val tracks = content.tracks
        if (!isActive(ServerContent.Playlists) || !content.complete) return@withContext OpenedPlaylist(tracks, false)
        val ids = tracks.map { it.id }
        c.state.remember(PlaylistCopy(playlist.id, playlist.name, ids))
        val edit = c.state.edits()[playlist.id] ?: return@withContext OpenedPlaylist(tracks, !playlist.readOnly)
        val merged = target(edit, ids)
        c.state.replaceEdit(playlist.id, edit, PlaylistEdit(ids, merged).takeIf { merged != ids })
        val byId = tracks.associateByTo(HashMap()) { it.id }
        val songs = merged.mapNotNull { id ->
            byId[id] ?: try {
                c.client.song(id)?.also { byId[id] = it }
            } catch (e: SubsonicException) {
                // Inzwischen auf dem Server gelöscht.
                if (e.code != 70) throw e
                null
            }
        }
        OpenedPlaylist(songs, !playlist.readOnly)
    }

    private fun target(edit: PlaylistEdit, current: List<String>): List<String> =
        if (PlaylistMerge.isInterruptedReplace(edit.base, edit.mine, current, SubsonicClient.PLAYLIST_PACKET)) edit.mine
        else PlaylistMerge.merge(edit.base, edit.mine, current)

    fun editPlaylist(id: String, before: List<String>, after: List<String>) {
        val c = connection ?: return
        if (!isActive(ServerContent.Playlists)) return
        scope.launch(writer) {
            c.state.editPlaylist(id, before, after)
            schedule(SOON_MS)
        }
    }

    private suspend fun syncPlaylists(c: Connection) {
        each(c.state.edits().entries) { (id, edit) ->
            val content = try {
                c.client.playlistContent(id)
            } catch (e: SubsonicException) {
                if (e.code != 70) throw e
                // Gelöscht; die Kopie bleibt wiederherstellbar.
                c.state.replaceEdit(id, edit, null)
                return@each
            }
            if (!content.complete) {
                c.state.replaceEdit(id, edit, null)
                throw SubsonicException(R.string.server_playlist_not_changed, SubsonicClient.PLAYLIST_REJECTED)
            }
            val current = content.tracks.map { it.id }
            val target = target(edit, current)
            val change = PlaylistMerge.change(current, target)
            try {
                c.client.changePlaylist(id, current, change)
            } catch (e: SubsonicException) {
                // Sonst kämen die Titel bei jedem Versuch noch einmal dazu.
                if (e.code == SubsonicClient.PLAYLIST_REJECTED) c.state.replaceEdit(id, edit, null)
                throw e
            }
            c.state.replaceEdit(id, edit, null)
            // Nicht jeder Server ersetzt den Inhalt wie vorgesehen. Dann melden, aber nicht ständig wiederholen.
            if (change is PlaylistMerge.Change.Replace && c.client.playlist(id).map { it.id } != target) throw SubsonicException(R.string.server_playlist_not_changed, SubsonicClient.PLAYLIST_REJECTED)
        }
    }

    suspend fun renamePlaylist(playlist: ServerPlaylist, name: String) = withContext(Dispatchers.IO) {
        val c = connection ?: throw SubsonicException(R.string.server_disabled)
        c.client.renamePlaylist(playlist.id, name)
    }

    /** Löscht auf dem Server; der Inhalt bleibt 30 Tage auf dem Gerät. */
    suspend fun deletePlaylist(playlist: ServerPlaylist) = withContext(Dispatchers.IO) {
        val c = connection ?: throw SubsonicException(R.string.server_disabled)
        val copy = PlaylistCopy(playlist.id, playlist.name, c.client.playlist(playlist.id).map { it.id })
        // Vorher gemerkt, die Antwort kann verloren gehen.
        c.state.remember(copy)
        c.client.deletePlaylist(playlist.id)
        c.state.remember(copy.copy(deletedMs = System.currentTimeMillis()))
        c.state.edits()[playlist.id]?.let { c.state.replaceEdit(playlist.id, it, null) }
        showDeleted(c)
    }

    /** Legt eine gelöschte Playlist auf dem Server neu an. */
    suspend fun restorePlaylist(copy: PlaylistCopy) = withContext(Dispatchers.IO) {
        val c = connection ?: throw SubsonicException(R.string.server_disabled)
        c.client.createPlaylist(copy.name, copy.ids)
        c.state.forgetCopy(copy.id)
        showDeleted(c)
    }
}
