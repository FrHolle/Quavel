package strawberrytag.android.data

import android.annotation.SuppressLint
import android.content.Context
import android.net.Uri
import android.provider.DocumentsContract
import android.util.AtomicFile
import android.util.Log
import java.io.File
import java.util.UUID
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import strawberrytag.android.R
import strawberrytag.android.TextException
import strawberrytag.android.data.PlaylistEdits.edit
import strawberrytag.android.data.PlaylistEdits.refreshed
import strawberrytag.android.data.PlaylistEdits.withFavorites
import strawberrytag.android.data.PlaylistEdits.withIds
import strawberrytag.android.sync.PlaylistAccess

/** Playlists auf dem Gerät und die Favoriten, in `playlists.json` im App-Speicher. Jede Änderung wird sofort geschrieben. */
class PlaylistStore private constructor(private val context: Context) : PlaylistAccess {
    private val file = AtomicFile(File(context.filesDir, FILE_NAME))
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val writing = Mutex()
    private var read = false
    private val _lists = MutableStateFlow(emptyList<LocalPlaylist>().withFavorites())
    override val lists: StateFlow<List<LocalPlaylist>> = _lists.asStateFlow()
    /** So steht es in der Datei. */
    private var written: List<LocalPlaylist>? = null
    @Volatile override var lost = false
        private set

    init {
        scope.launch { change { it } }
    }

    /** Wartet, bis die Datei gelesen ist; vorher stehen in [lists] nur leere Favoriten. */
    suspend fun awaitRead() = withContext(Dispatchers.IO) { change { it } }

    data class Imported(val name: String, val found: Int, val total: Int)

    fun create(name: String, songs: List<Song>): String {
        val id = UUID.randomUUID().toString()
        change { it + LocalPlaylist(id, name.trim().take(MAX_NAME), songs.map(::PlaylistEntry).take(PlaylistEdits.MAX_ENTRIES)) }
        return id
    }

    fun rename(id: String, name: String) = change { lists -> lists.map { if (it.id == id && !it.isFavorites) it.copy(name = name.trim().take(MAX_NAME)) else it } }

    fun delete(id: String) = change { lists -> lists.filterNot { it.id == id && !it.isFavorites } }

    fun add(id: String, songs: List<Song>) = change { lists ->
        lists.edit(id) { old ->
            val new = songs.map(::PlaylistEntry)
            // Ein Favorit ist ein Titel nur einmal, in einer eigenen Playlist darf er mehrfach stehen.
            if (id == LocalPlaylist.FAVORITES) old + new.filter { entry -> old.none { it.path == entry.path } }.distinctBy { it.path } else old + new
        }
    }

    fun setFavorite(song: Song, favorite: Boolean) {
        if (favorite) add(LocalPlaylist.FAVORITES, listOf(song))
        else change { lists ->
            val matcher = PlaylistMatcher(listOf(song))
            lists.edit(LocalPlaylist.FAVORITES) { old -> old.filter { it.path != song.path && (it.id != song.id || matcher.find(it) == null) } }
        }
    }

    /** Setzt die Einträge neu, z. B. nach dem Verschieben oder Entfernen. */
    fun setEntries(id: String, entries: List<PlaylistEntry>) = change { lists -> lists.edit(id) { entries } }

    /** Nach dem Einlesen der Bibliothek: neue Pfade, Tags und IDs übernehmen. */
    fun refresh(songs: List<Song>) {
        if (songs.isEmpty()) return
        change { it.refreshed(PlaylistMatcher(songs)) }
    }

    suspend fun export(songs: List<Song>, target: Uri) = withContext(Dispatchers.IO) {
        val out = context.contentResolver.openOutputStream(target, "wt") ?: throw TextException(R.string.transfer_not_writable)
        out.use { it.write(M3u.write(songs, folderOf(target)).toByteArray(Charsets.UTF_8)) }
    }

    /** Legt aus einer M3U-Datei eine neue Playlist an; nicht gefundene Titel fehlen darin. */
    suspend fun import(source: Uri, name: String, songs: List<Song>): Imported = withContext(Dispatchers.IO) {
        val input = context.contentResolver.openInputStream(source) ?: throw TextException(R.string.transfer_unreadable)
        val data = input.use { it.readAtMost(MAX_IMPORT_BYTES) } ?: throw TextException(R.string.transfer_too_large)
        val lines = M3u.read(data).take(PlaylistEdits.MAX_ENTRIES)
        val matcher = PlaylistMatcher(songs)
        val found = lines.mapNotNull(matcher::find)
        if (found.isEmpty()) throw TextException(R.string.playlist_import_nothing)
        create(name, found)
        Imported(name, found.size, lines.size)
    }

    private fun change(edit: (List<LocalPlaylist>) -> List<LocalPlaylist>) {
        synchronized(this) {
            readOnce()
            val new = edit(_lists.value).withIds()
            if (new == _lists.value) return
            _lists.value = new
        }
        scope.launch { writing.withLock { write(_lists.value) } }
    }

    override fun snapshot(): List<LocalPlaylist> = synchronized(this) {
        change { it }
        _lists.value
    }

    override fun replace(old: List<LocalPlaylist>, new: List<LocalPlaylist>): Boolean = synchronized(this) {
        if (_lists.value !== old) return false
        if (new !== old) {
            _lists.value = new
            scope.launch { writing.withLock { write(_lists.value) } }
        }
        true
    }

    override fun flush(): Boolean = runBlocking {
        writing.withLock {
            val lists = _lists.value
            write(lists)
            written === lists
        }
    }

    private fun readOnce() {
        if (read) return
        read = true
        try {
            if (file.baseFile.exists()) {
                _lists.value = PlaylistFile.fromJson(String(file.readFully(), Charsets.UTF_8)).withFavorites()
                written = _lists.value
            } else lost = true
        } catch (e: Exception) {
            Log.w(TAG, "Playlists nicht lesbar", e)
            lost = true
            // Zur Seite legen statt überschreiben.
            runCatching { file.baseFile.copyTo(File(context.filesDir, "$FILE_NAME.defekt"), overwrite = true) }
        }
    }

    /** Nur mit [writing]. */
    private fun write(lists: List<LocalPlaylist>) {
        if (written === lists) return
        val out = try { file.startWrite() } catch (e: Exception) { Log.w(TAG, "Playlists nicht schreibbar", e); return }
        try {
            out.write(PlaylistFile.toJson(lists).toByteArray(Charsets.UTF_8))
            file.finishWrite(out)
            written = lists
        } catch (e: Exception) {
            file.failWrite(out)
            Log.w(TAG, "Playlists nicht schreibbar", e)
        }
    }

    companion object {
        private const val TAG = "PlaylistStore"
        private const val FILE_NAME = "playlists.json"
        private const val MAX_NAME = 200
        private const val MAX_IMPORT_BYTES = 8 * 1024 * 1024

        /** Kennt nur den Kontext der ganzen App. */
        @SuppressLint("StaticFieldLeak")
        @Volatile private var instance: PlaylistStore? = null

        /** Einer für Oberfläche, Bibliothek und Android Auto. */
        fun get(context: Context): PlaylistStore = instance ?: synchronized(this) {
            instance ?: PlaylistStore(context.applicationContext).also { instance = it }
        }

        /** null, wenn mehr als [max] Bytes kommen. */
        internal fun java.io.InputStream.readAtMost(max: Int): ByteArray? {
            val out = java.io.ByteArrayOutputStream()
            val buffer = ByteArray(64 * 1024)
            while (true) {
                val n = read(buffer)
                if (n < 0) return out.toByteArray()
                out.write(buffer, 0, n)
                if (out.size() > max) return null
            }
        }

        /** Ordner einer Datei im gemeinsamen Speicher; null bei anderen Speicherorten, etwa in einer Cloud. */
        private fun folderOf(uri: Uri): String? = runCatching {
            if (uri.authority != "com.android.externalstorage.documents") return null
            val (volume, path) = DocumentsContract.getDocumentId(uri).split(':', limit = 2)
            path.substringBeforeLast('/', "").takeIf { volume == "primary" }
        }.getOrNull()
    }
}
