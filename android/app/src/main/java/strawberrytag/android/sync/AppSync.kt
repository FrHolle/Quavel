package strawberrytag.android.sync

import android.content.Context
import android.content.Intent
import android.content.SharedPreferences
import android.net.Uri
import android.provider.DocumentsContract
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import android.util.Log
import androidx.core.content.edit
import java.io.File
import java.security.KeyStore
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.delay
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.flatMapLatest
import kotlinx.coroutines.flow.flowOf
import kotlinx.coroutines.flow.merge
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import strawberrytag.android.BuildConfig
import strawberrytag.android.R
import strawberrytag.android.TextException
import strawberrytag.android.UiText
import strawberrytag.android.data.PlaylistStore
import strawberrytag.android.data.Song
import strawberrytag.android.resume.AppResume
import strawberrytag.android.resume.ResumeStore
import strawberrytag.android.tagging.TagIO
import strawberrytag.android.uiText

/**
 * Abgleich über einen Sync-Ordner (docs/sync-format-v1.md), standardmäßig aus. Was abgeglichen wird, steht in den Modulen ([SyncModule]).
 * Läuft beim Start, 10 Sekunden nach Pause oder Stopp, alle 5 Minuten, solange die App lebt, und wenn die App
 * in den Hintergrund geht. Der Schlüssel eines verschlüsselten Ordners liegt mit einem Schlüssel aus dem
 * Android Keystore verschlüsselt in den SharedPreferences `resume_sync`.
 */
object AppSync {
    enum class Status { OFF, NEEDS_PASSPHRASE, IDLE, SYNCING, ERROR }

    data class State(
        val status: Status = Status.OFF,
        val message: UiText? = null,
        val folderName: String = "",
        val encrypted: Boolean = false,
        val lastSyncMs: Long = 0,
        val keyInMemoryOnly: Boolean = false,
    )

    /** Was im gewählten Ordner liegt, bevor man ihn einrichtet oder ihm beitritt. */
    data class Inspection(val exists: Boolean, val encrypted: Boolean, val error: UiText? = null)

    private const val TAG = "AppSync"
    private const val PREFS = "resume_sync"
    private const val KEY_ENABLED = "enabled"
    private const val KEY_TREE = "tree"
    private const val KEY_IDENTITY = "identity"
    private const val KEY_IDENTITY_IV = "identity_iv"
    private const val KEYSTORE_ALIAS = "strawberrytag_resume_sync"
    private const val KEY_RATINGS = "ratings"
    private const val KEY_PLAYS = "playcounts"
    private const val KEY_PLAYLISTS = "playlists"
    private const val KEY_TAGS = "tags"
    private const val TAGS_DELAY_MS = 10_000L
    private const val PERIOD_MS = 5 * 60_000L

    private val _state = MutableStateFlow(State())
    val state: StateFlow<State> = _state.asStateFlow()

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val mutex = Mutex()
    private var started = false
    /** Je Modul ein geplanter Lauf, null für alle: Ein gehörter Titel soll eine frische Hörposition nicht aufhalten. */
    private val scheduled = HashMap<SyncModule?, Job>()
    private lateinit var app: Context
    private lateinit var prefs: SharedPreferences
    private lateinit var store: ResumeStore
    private lateinit var clock: SyncClock
    private lateinit var modules: List<SyncModule>
    private val librarySongs = MutableStateFlow<List<Song>?>(null)
    /** Erst angelegt, wenn die Bibliothek eingelesen ist. */
    private var library: SyncModule.Library? = null
    /** Zuletzt in [library] übernommene Titel. */
    private var knownSongs: List<Song>? = null
    @Volatile private var identity: ByteArray? = null

    /** Bewertungen und Zähler gibt es auch ohne Sync. */
    private val titles = MutableStateFlow<TitleStore?>(null)
    /** Der Reihe nach, damit von zwei Bewertungen die letzte gilt. */
    private val edits = Dispatchers.IO.limitedParallelism(1)
    private val titleModule = TitleSyncModule(titles, { options.value.ratings }, { options.value.plays })

    /** Was außer den Hörpositionen abgeglichen wird. */
    data class Options(val ratings: Boolean = false, val plays: Boolean = false, val playlists: Boolean = false, val tags: Boolean = false)

    private val _options = MutableStateFlow(Options())
    val options: StateFlow<Options> = _options.asStateFlow()
    /** Was sich beim Start des Abgleichs ändern würde, solange er nicht bestätigt ist. */
    val preview: StateFlow<TitleStore.Preview?> = titleModule.preview

    private lateinit var playlistModule: PlaylistSyncModule
    private val _playlistSync = MutableStateFlow(PlaylistSync())

    data class PlaylistSync(
        /** Was sich beim Start des Abgleichs ändern würde, solange er nicht bestätigt ist. */
        val preview: PlaylistSyncModule.Preview? = null,
        /** Kennungen der abgeglichenen Playlists; beim Löschen wird gefragt, wo. */
        val synced: Set<String> = emptySet(),
        /** Lassen sich zurückholen. */
        val removed: List<SyncPlaylists.Removed> = emptyList(),
    )
    val playlistSync: StateFlow<PlaylistSync> = _playlistSync.asStateFlow()

    /** Tag-Änderungen anderer Geräte, über die der Nutzer entscheidet. */
    data class TagSync(
        val proposals: List<TagProposal> = emptyList(),
        /** Eigene Änderungen, für die in der Datei gerade kein Platz ist. */
        val waiting: Int = 0,
    ) {
        val open get() = proposals.count { it.isOpen }
    }

    private class TagParts(val store: TagChangeStore, val songs: SyncSongs, val proposer: TagProposer, val applier: TagApplier)

    private val tagStore = MutableStateFlow<TagChangeStore?>(null)
    private val tagModule = TagSyncModule(tagStore, { options.value.tags }, ::absorbTags)
    private lateinit var tagJournal: TagJournal
    @Volatile private var tagParts: TagParts? = null
    @Volatile private var songsById: Map<Long, Song> = emptyMap()
    /** Die Vorschau liest Musikdateien, die gerade nicht geschrieben werden dürfen. */
    private val tagMutex = Mutex()
    private val tagsDirty = Channel<Unit>(Channel.CONFLATED)
    private val _tagSync = MutableStateFlow(TagSync())
    val tagSync: StateFlow<TagSync> = _tagSync.asStateFlow()

    /** Bewertung und Zähler nach ID im MediaStore. */
    @OptIn(ExperimentalCoroutinesApi::class)
    val stats: StateFlow<Map<Long, SongStats>> =
        titles.flatMapLatest { it?.stats ?: flowOf(emptyMap()) }.stateIn(scope, SharingStarted.Eagerly, emptyMap())

    private val appName get() = "strawberrytag-android/${BuildConfig.VERSION_NAME}"

    /** Einmal je Prozess, aus der Oberfläche und dem Wiedergabedienst; ersetzt die Uhr des Lesezeichen-Speichers. */
    @Synchronized fun start(context: Context) {
        if (started) return
        started = true
        app = context.applicationContext
        prefs = app.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        store = AppResume.store(app)
        clock = SyncClock(store.deviceId)
        _options.value = Options(prefs.getBoolean(KEY_RATINGS, false), prefs.getBoolean(KEY_PLAYS, false), prefs.getBoolean(KEY_PLAYLISTS, false), prefs.getBoolean(KEY_TAGS, false))
        playlistModule = PlaylistSyncModule(PlaylistStore.get(app), { knownSongs.orEmpty() }, { SqlitePlaylistStorage(it as SqliteSyncState) }, { options.value.playlists })
        scope.launch {
            combine(playlistModule.preview, playlistModule.synced, playlistModule.removed, ::PlaylistSync).collect { _playlistSync.value = it }
        }
        tagJournal = TagJournal(File(app.filesDir, "tag-journal"))
        updateTagRecording()
        scope.launch { tagJournal.added.collect { if (enabled && tagModule.enabled) schedule(TAGS_DELAY_MS, tagModule) } }
        scope.launch { tagModule.remote.collect { tagsDirty.trySend(Unit) } }
        scope.launch { tagStore.filterNotNull().collectLatest { merge(it.edited, it.waiting).collect { tagsDirty.trySend(Unit) } } }
        scope.launch {
            for (dirty in tagsDirty) {
                // Mehrere Änderungen auf einmal, etwa beim Übernehmen.
                delay(300)
                runCatching { buildTagProposals() }.onFailure { Log.w(TAG, "Tag-Änderungen nicht geprüft", it) }
            }
        }
        modules = listOf(ResumeSyncModule(store, ::toOrgJson), titleModule, playlistModule, tagModule)
        modules.forEach { it.attach(clock) }
        for (module in modules) scope.launch { module.changed.collect { if (enabled && module.enabled) schedule(it, module) } }
        // Jede neu gelesene Bibliothek, damit auch Änderungen zwischen zwei Abgleichen ihre früheren Schlüssel behalten.
        scope.launch {
            librarySongs.filterNotNull().collect {
                mutex.withLock { runCatching { updateLibrary() }.onFailure { e -> Log.w(TAG, "Sync-Daten nicht aktualisiert", e) } }
            }
        }
        scope.launch {
            while (true) {
                delay(PERIOD_MS)
                if (enabled) runLocked()
            }
        }
        if (enabled) {
            identity = loadKey()
            schedule(1_000)
        } else {
            _state.value = State()
        }
    }

    private val enabled get() = prefs.getBoolean(KEY_ENABLED, false) && prefs.getString(KEY_TREE, null) != null

    private val tree: Uri? get() = prefs.getString(KEY_TREE, null)?.let(Uri::parse)

    /** Die Bibliothek wurde ganz eingelesen, mit den Tags aus den Dateien. */
    fun libraryRead(songs: List<Song>) {
        librarySongs.value = songs
    }

    /** Bringt [library] auf den Stand der Bibliothek; null, solange sie noch nicht eingelesen ist. */
    private fun updateLibrary(): SyncModule.Library? {
        val songs = librarySongs.value ?: return null
        val current = library ?: SqliteSyncState(app).let { SyncModule.Library(it, SyncSongs(it)) }.also { library = it }
        if (songs !== knownSongs) {
            current.songs.update(songs.map { it.toLocalSong() })
            knownSongs = songs
            songsById = songs.associateBy { it.id }
            tagsDirty.trySend(Unit)
            val known = titles.value
            if (known != null) known.songsChanged()
            else {
                titles.value = TitleStore(current.state, SqliteTitleStorage(current.state as SqliteSyncState), current.songs, clock)
                val tags = TagChangeStore(current.state, SqliteTagChangeStorage(current.state as SqliteSyncState), current.songs, clock)
                tagParts = TagParts(tags, current.songs, TagProposer(tags, current.songs, ::tagsOf), TagApplier(tags, ::tagsOf) { id, fields, check ->
                    TagIO.writeChecked(app, songsById[id] ?: throw TextException(R.string.tag_changes_outdated), fields, check)
                })
                tagStore.value = tags
                // Der erste Lauf war vielleicht schon, da fehlte die Bibliothek noch.
                if (enabled && modules.any { it.enabled && it.usesSongs }) schedule(1_000)
            }
        }
        return current
    }

    /** Im Ordner liegen neuere Dateien dieses Geräts, als es selbst geschrieben hat: Die App-Daten wurden kopiert oder zurückgeholt. */
    private fun changeDeviceId() {
        val deviceId = ResumeStore.newDeviceId()
        Log.i(TAG, "Neue Geräte-ID, die App-Daten wurden kopiert")
        AppResume.setDeviceId(app, deviceId)
        clock.changeDeviceId(deviceId)
        library?.state?.forgetSeqs()
        modules.forEach { it.deviceIdChanged(deviceId) }
    }

    private fun edit(block: (TitleStore) -> Unit) {
        scope.launch(edits) {
            // Gleich nach dem Start läuft vielleicht schon ein Titel, bevor die Bibliothek eingelesen ist.
            val store = titles.filterNotNull().first()
            runCatching { block(store) }.onFailure { Log.w(TAG, "Bewertung oder Zähler nicht gespeichert", it) }
        }
    }

    /** [rating] 0 bis 1, 0 entfernt die Bewertung. */
    fun rate(songIds: Collection<Long>, rating: Double) = edit { it.rate(songIds, rating) }

    /** Der Titel lief bis zum Ende. */
    fun played(songId: Long) {
        val now = System.currentTimeMillis() / 1000
        edit { it.played(songId, now) }
    }

    /** Der Titel lief lange genug für „Zuletzt gehört“. */
    fun listened(songId: Long) {
        val now = System.currentTimeMillis() / 1000
        edit { it.listened(songId, now) }
    }

    fun setOptions(options: Options) {
        prefs.edit { putBoolean(KEY_RATINGS, options.ratings); putBoolean(KEY_PLAYS, options.plays); putBoolean(KEY_PLAYLISTS, options.playlists); putBoolean(KEY_TAGS, options.tags) }
        _options.value = options
        titleModule.optionsChanged()
        playlistModule.optionsChanged()
        updateTagRecording()
        syncSoon()
    }

    /** Aufgezeichnet wird nur, was auch abgeglichen werden soll. */
    private fun updateTagRecording() {
        TagIO.journal = tagJournal.takeIf { enabled && options.value.tags }
        tagsDirty.trySend(Unit)
    }

    private fun tagsOf(collectionId: Long): Map<String, List<String>>? = songsById[collectionId]?.let { TagIO.syncValues(app, it) }

    private fun absorbTags(store: TagChangeStore) = store.absorb(tagJournal, ::tagsOf)

    private suspend fun buildTagProposals() {
        val parts = tagParts
        if (!enabled || !options.value.tags || parts == null) {
            _tagSync.value = TagSync()
            return
        }
        tagMutex.withLock {
            // Erst die eigenen Änderungen, sonst sähen sie aus wie von einem anderen Programm.
            absorbTags(parts.store)
            _tagSync.value = TagSync(parts.proposer.build(tagModule.remote.value), parts.store.waiting.value)
        }
    }

    /** Der Titel zu einer Kennung aus [TagProposal]. */
    fun tagSong(id: Long): Song? = tagParts?.songs?.entry(id)?.let { songsById[it.collectionId] }

    /** [id] im MediaStore. */
    fun songByCollectionId(id: Long): Song? = songsById[id]

    /** Der Nutzer hat bei mehreren passenden Titeln einen gewählt. */
    suspend fun chooseTagSong(change: TagChange, id: Long) = withContext(Dispatchers.IO) {
        tagParts?.proposer?.choose(change, id)
        tagsDirty.trySend(Unit)
    }

    suspend fun tagCoverSeen(proposal: TagProposal) = withContext(Dispatchers.IO) {
        val id = proposal.id ?: return@withContext
        tagParts?.store?.coverSeen(id, proposal.changes)
    }

    /** Braucht die Schreibfreigabe für die Dateien. */
    suspend fun applyTags(choices: List<TagChoice>): TagApplier.Result? = changeTags { it.apply(choices) }

    suspend fun undoTags(taken: List<TagApplier.Taken>): TagApplier.Result? = changeTags { it.undo(taken) }

    private suspend fun changeTags(block: suspend (TagApplier) -> TagApplier.Result): TagApplier.Result? = withContext(Dispatchers.IO) {
        val parts = tagParts ?: return@withContext null
        val result = tagMutex.withLock {
            absorbTags(parts.store)
            block(parts.applier)
        }
        buildTagProposals()
        result
    }

    /** Löscht eine Playlist; [everywhere] zählt nur, wenn sie abgeglichen wird. */
    fun deletePlaylist(id: String, everywhere: Boolean) {
        if (started && enabled && id in playlistSync.value.synced) playlistModule.deleting(id, everywhere)
        PlaylistStore.get(app).delete(id)
    }

    /** Holt eine entfernte Playlist zurück, siehe [PlaylistSync.removed]. */
    suspend fun restorePlaylist(list: String) = withContext(Dispatchers.IO) {
        mutex.withLock {
            playlistModule.restore(list)
            runSync()
        }
    }

    /** Die Vorschau ist bestätigt: Ab jetzt wird übernommen und geschrieben. */
    suspend fun confirmContents() = withContext(Dispatchers.IO) {
        mutex.withLock {
            titleModule.confirm()
            playlistModule.confirm()
            runSync()
        }
    }

    /** Bald abgleichen, etwa wenn die App in den Hintergrund geht. */
    fun syncSoon() {
        if (started && enabled) schedule(0)
    }

    @Synchronized private fun schedule(delayMs: Long, module: SyncModule? = null) {
        scheduled[module]?.cancel()
        scheduled[module] = scope.launch {
            delay(delayMs)
            runLocked()
        }
    }

    private suspend fun runLocked() = mutex.withLock { runSync() }

    private fun folderFor(uri: Uri) = SyncFolder(SafSyncDir(app.contentResolver, uri))

    private fun runSync() {
        val uri = tree ?: return
        val base = _state.value.copy(folderName = folderName(uri), keyInMemoryOnly = _state.value.keyInMemoryOnly)
        _state.value = base.copy(status = Status.SYNCING, message = null)
        try {
            val folder = folderFor(uri)
            folder.open()
            folder.checkEncryptionKept(identity)
            if (folder.encrypted && !folder.isKeyOfFolder(identity)) {
                _state.value = base.copy(status = Status.NEEDS_PASSPHRASE, encrypted = true, message = UiText.Res(R.string.sync_enter_passphrase))
                return
            }
            val library = updateLibrary()
            fun run() = SyncRun.runModules(modules, folder, SyncModule.Context(clock.deviceId, identity, appName), library)
            val first = run()
            val result = if (first.profileCopied) { changeDeviceId(); run() } else first
            if (result.applied > 0) Log.i(TAG, "${result.applied} Einträge übernommen")
            val notes = buildList {
                addAll(result.errors)
                if (result.clockAhead) add(UiText.Res(R.string.sync_clock_ahead))
            }
            _state.value = base.copy(status = Status.IDLE, encrypted = folder.encrypted, lastSyncMs = System.currentTimeMillis(), message = if (notes.isEmpty()) null else UiText.Lines(notes))
        } catch (e: SyncException) {
            _state.value = base.copy(status = Status.ERROR, message = e.text)
        } catch (e: Exception) {
            Log.w(TAG, "Sync fehlgeschlagen", e)
            _state.value = base.copy(status = Status.ERROR, message = UiText.Res(R.string.sync_failed, e.uiText()))
        }
    }

    /** Liest das Manifest des gewählten Ordners. */
    suspend fun inspect(context: Context, uri: Uri): Inspection = withContext(Dispatchers.IO) {
        try {
            val folder = SyncFolder(SafSyncDir(context.applicationContext.contentResolver, uri))
            if (!folder.exists()) Inspection(exists = false, encrypted = false)
            else {
                folder.open()
                Inspection(exists = true, encrypted = folder.encrypted)
            }
        } catch (e: SyncException) {
            Inspection(exists = true, encrypted = false, error = e.text)
        } catch (e: Exception) {
            Inspection(exists = false, encrypted = false, error = UiText.Res(R.string.sync_folder_unreadable, e.uiText()))
        }
    }

    /**
     * Richtet den Ordner ein (mit Passphrase verschlüsselt) oder tritt ihm bei, dann erster Abgleich.
     * Gibt eine Fehlermeldung zurück oder null.
     */
    suspend fun setup(context: Context, uri: Uri, passphrase: String?): UiText? = withContext(Dispatchers.IO) {
        start(context)
        mutex.withLock {
            try {
                app.contentResolver.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION)
                val folder = folderFor(uri)
                val newIdentity = if (folder.exists()) {
                    folder.open()
                    if (folder.encrypted) {
                        if (passphrase.isNullOrEmpty()) throw SyncException(R.string.sync_encrypted_enter_passphrase)
                        folder.unlock(passphrase)
                    } else null
                } else {
                    folder.create(passphrase)
                }
                val old = tree
                prefs.edit { putBoolean(KEY_ENABLED, true); putString(KEY_TREE, uri.toString()) }
                if (old != uri) tagModule.folderChanged()
                updateTagRecording()
                if (old != null && old != uri) releasePermission(old)
                identity = newIdentity
                val inMemory = if (newIdentity != null) !saveKey(newIdentity) else { deleteKey(); false }
                _state.value = State(status = Status.IDLE, folderName = folderName(uri), encrypted = folder.encrypted, keyInMemoryOnly = inMemory)
                runSync()
                null
            } catch (e: SyncException) {
                e.text
            } catch (e: Exception) {
                Log.w(TAG, "Einrichten fehlgeschlagen", e)
                UiText.Res(R.string.sync_setup_failed, e.uiText())
            }
        }
    }

    /** Schlüssel mit der Passphrase entsperren, wenn er auf diesem Gerät fehlt. */
    suspend fun unlock(passphrase: String): UiText? = withContext(Dispatchers.IO) {
        mutex.withLock {
            val uri = tree ?: return@withLock UiText.Res(R.string.sync_no_folder)
            try {
                val folder = folderFor(uri)
                folder.open()
                val newIdentity = folder.unlock(passphrase)
                identity = newIdentity
                _state.value = _state.value.copy(keyInMemoryOnly = !saveKey(newIdentity))
                runSync()
                null
            } catch (e: SyncException) {
                e.text
            } catch (e: Exception) {
                // Zum Beispiel, wenn der Zugriff auf den Ordner inzwischen entzogen wurde.
                Log.w(TAG, "Entsperren fehlgeschlagen", e)
                UiText.Res(R.string.sync_folder_unreadable, e.uiText())
            }
        }
    }

    suspend fun syncNow() = withContext(Dispatchers.IO) { runLocked() }

    /** Auf diesem Gerät ausschalten; der Ordner und die Dateien der anderen Geräte bleiben. */
    suspend fun disable() = withContext(Dispatchers.IO) {
        mutex.withLock {
            synchronized(this@AppSync) { scheduled.values.forEach { it.cancel() } }
            tree?.let(::releasePermission)
            prefs.edit { putBoolean(KEY_ENABLED, false); remove(KEY_TREE) }
            deleteKey()
            identity = null
            playlistModule.turnedOff()
            tagModule.folderChanged()
            updateTagRecording()
            _state.value = State()
        }
    }

    private fun releasePermission(uri: Uri) {
        try {
            app.contentResolver.releasePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION)
        } catch (e: SecurityException) {
        }
    }

    private fun folderName(uri: Uri): String = try {
        val doc = DocumentsContract.buildDocumentUriUsingTree(uri, DocumentsContract.getTreeDocumentId(uri))
        app.contentResolver.query(doc, arrayOf(DocumentsContract.Document.COLUMN_DISPLAY_NAME), null, null, null)?.use {
            if (it.moveToFirst()) it.getString(0) else null
        } ?: uri.lastPathSegment.orEmpty()
    } catch (e: Exception) {
        uri.lastPathSegment.orEmpty()
    }

    /** Unbekannte Felder anderer Geräte in org.json-Werte für `hoerpositionen.json`. */
    private fun toOrgJson(value: Any?): Any? = when (value) {
        null, SyncJson.JSON_NULL -> JSONObject.NULL
        is Map<*, *> -> JSONObject().apply { value.forEach { (k, v) -> put(k.toString(), toOrgJson(v)) } }
        is List<*> -> JSONArray().apply { value.forEach { put(toOrgJson(it)) } }
        else -> value
    }

    // Schlüssel im Android Keystore

    private fun keystoreKey(): SecretKey {
        val ks = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        (ks.getKey(KEYSTORE_ALIAS, null) as? SecretKey)?.let { return it }
        val generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore")
        generator.init(
            KeyGenParameterSpec.Builder(KEYSTORE_ALIAS, KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256)
                .build(),
        )
        return generator.generateKey()
    }

    /** false, wenn der Keystore nicht geht; dann bleibt der Schlüssel nur bis zum Ende des Prozesses. */
    private fun saveKey(identity: ByteArray): Boolean = try {
        val cipher = Cipher.getInstance("AES/GCM/NoPadding").apply { init(Cipher.ENCRYPT_MODE, keystoreKey()) }
        val sealed = cipher.doFinal(identity)
        prefs.edit {
            putString(KEY_IDENTITY, Base64.encodeToString(sealed, Base64.NO_WRAP))
            putString(KEY_IDENTITY_IV, Base64.encodeToString(cipher.iv, Base64.NO_WRAP))
        }
        true
    } catch (e: Exception) {
        Log.w(TAG, "Schlüssel nicht im Keystore gespeichert", e)
        prefs.edit { remove(KEY_IDENTITY); remove(KEY_IDENTITY_IV) }
        false
    }

    private fun loadKey(): ByteArray? = try {
        val sealed = prefs.getString(KEY_IDENTITY, null)?.let { Base64.decode(it, Base64.NO_WRAP) }
        val iv = prefs.getString(KEY_IDENTITY_IV, null)?.let { Base64.decode(it, Base64.NO_WRAP) }
        if (sealed == null || iv == null) null
        else Cipher.getInstance("AES/GCM/NoPadding").apply { init(Cipher.DECRYPT_MODE, keystoreKey(), GCMParameterSpec(128, iv)) }.doFinal(sealed)
    } catch (e: Exception) {
        Log.w(TAG, "Schlüssel nicht lesbar", e)
        null
    }

    private fun deleteKey() {
        prefs.edit { remove(KEY_IDENTITY); remove(KEY_IDENTITY_IV) }
        try {
            KeyStore.getInstance("AndroidKeyStore").apply { load(null) }.deleteEntry(KEYSTORE_ALIAS)
        } catch (e: Exception) {
        }
    }
}
