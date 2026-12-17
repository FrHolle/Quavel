package strawberrytag.android.server

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import strawberrytag.android.data.Song

/** Alben und Suche auf dem eigenen Server, nur im Speicher. Geladen wird erst, wenn man den Server-Bereich öffnet. */
class ServerLibrary(private val scope: CoroutineScope) {
    data class State(
        val enabled: Boolean = false,
        val loading: Boolean = false,
        val albums: List<ServerAlbum> = emptyList(),
        val loaded: Boolean = false,
        val error: String? = null,
        val query: String = "",
        val searching: Boolean = false,
        val search: ServerSearch? = null,
    )

    private val _state = MutableStateFlow(State(enabled = ServerAccess.enabled))
    val state: StateFlow<State> = _state.asStateFlow()

    private var loadJob: Job? = null
    private var searchJob: Job? = null

    /** Nach Änderungen in den Einstellungen: alles vergessen und beim nächsten Öffnen neu laden. */
    fun settingsChanged() {
        loadJob?.cancel()
        searchJob?.cancel()
        _state.value = State(enabled = ServerAccess.enabled)
    }

    fun loadIfNeeded() {
        val s = _state.value
        if (s.enabled && !s.loaded && !s.loading) refresh()
    }

    fun refresh() {
        val client = ServerAccess.client() ?: return settingsChanged()
        loadJob?.cancel()
        loadJob = scope.launch {
            _state.update { it.copy(loading = true, error = null) }
            val all = ArrayList<ServerAlbum>()
            try {
                // Höchstens 40 Seiten (20 000 Alben), damit ein fehlerhafter Server keine Endlosschleife auslöst.
                for (page in 0 until 40) {
                    val albums = client.albums(page * SubsonicClient.PAGE_SIZE)
                    all += albums
                    _state.update { it.copy(albums = all.toList()) }
                    if (albums.size < SubsonicClient.PAGE_SIZE) break
                }
                _state.update { it.copy(loading = false, loaded = true, albums = all.distinctBy { a -> a.id }) }
            } catch (e: kotlinx.coroutines.CancellationException) {
                throw e
            } catch (e: Exception) {
                _state.update { it.copy(loading = false, loaded = true, error = message(e)) }
            }
        }
    }

    fun search(query: String) {
        val q = query.trim()
        if (q == _state.value.query) return
        searchJob?.cancel()
        if (q.isEmpty()) {
            _state.update { it.copy(query = "", search = null, searching = false) }
            return
        }
        val client = ServerAccess.client() ?: return
        _state.update { it.copy(query = q, searching = true) }
        searchJob = scope.launch {
            // Erst nach einer kurzen Tipppause suchen, nicht bei jedem Buchstaben.
            delay(400)
            try {
                val result = client.search(q)
                _state.update { it.copy(search = result, searching = false, error = null) }
            } catch (e: kotlinx.coroutines.CancellationException) {
                throw e
            } catch (e: Exception) {
                _state.update { it.copy(searching = false, error = message(e)) }
            }
        }
    }

    suspend fun albumSongs(album: ServerAlbum): List<Song> {
        val client = ServerAccess.client() ?: throw SubsonicException("Die Server-Anbindung ist ausgeschaltet")
        return client.album(album.id).map(ServerAccess::toSong)
    }

    companion object {
        /** Meldung für die Oberfläche; Netzwerkfehler ohne Adresse. */
        fun message(e: Exception): String = when (e) {
            is SubsonicException -> e.message.orEmpty()
            is java.net.UnknownHostException -> "Server nicht gefunden"
            is java.net.SocketTimeoutException -> "Zeitüberschreitung"
            is javax.net.ssl.SSLException -> "Sichere Verbindung fehlgeschlagen (Zertifikat?)"
            is java.io.IOException -> "Verbindung fehlgeschlagen"
            else -> "Unerwarteter Fehler"
        }
    }
}
