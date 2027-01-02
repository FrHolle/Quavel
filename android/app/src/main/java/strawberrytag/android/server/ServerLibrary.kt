package strawberrytag.android.server

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.data.Song
import strawberrytag.android.radio.RadioStation
import strawberrytag.android.radio.StreamAddress
import strawberrytag.android.radio.webAddress

/** Alben und Suche auf dem eigenen Server, nur im Speicher. Geladen wird erst, wenn man den Server-Bereich öffnet. */
class ServerLibrary(private val scope: CoroutineScope) {
    data class State(
        val enabled: Boolean = false,
        val loading: Boolean = false,
        val albums: List<ServerAlbum> = emptyList(),
        val loaded: Boolean = false,
        val error: UiText? = null,
        val query: String = "",
        val searching: Boolean = false,
        val search: ServerSearch? = null,
        /** Favoriten; null, solange nicht geladen. */
        val starred: List<Song>? = null,
        val starredIds: Set<String> = emptySet(),
        val playlists: List<ServerPlaylist>? = null,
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
                // Favoriten gleich mit, damit das Herz im Player stimmt.
                loadStarred()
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

    fun loadStarred() {
        val client = ServerAccess.client() ?: return
        scope.launch {
            try {
                val songs = client.starred().map(ServerAccess::toSong)
                _state.update { it.copy(starred = songs, starredIds = songs.mapNotNull { s -> ServerAccess.trackId(s.uri) }.toSet()) }
            } catch (e: kotlinx.coroutines.CancellationException) {
                throw e
            } catch (e: Exception) {
                _state.update { it.copy(error = message(e)) }
            }
        }
    }

    fun loadPlaylists() {
        val client = ServerAccess.client() ?: return
        scope.launch {
            try {
                val lists = client.playlists().sortedWith(compareBy(String.CASE_INSENSITIVE_ORDER) { it.name })
                _state.update { it.copy(playlists = lists) }
            } catch (e: kotlinx.coroutines.CancellationException) {
                throw e
            } catch (e: Exception) {
                _state.update { it.copy(error = message(e)) }
            }
        }
    }

    /** Favorit setzen oder entfernen; die Anzeige wechselt sofort und springt bei einem Fehler zurück. Liefert eine Meldung bei Fehlern. */
    suspend fun setStarred(trackId: String, starred: Boolean): UiText? {
        val client = ServerAccess.client() ?: return UiText.Res(R.string.server_disabled)
        val before = _state.value.starredIds
        _state.update { it.copy(starredIds = if (starred) before + trackId else before - trackId) }
        return try {
            client.setStarred(trackId, starred)
            loadStarred()
            null
        } catch (e: kotlinx.coroutines.CancellationException) {
            throw e
        } catch (e: Exception) {
            _state.update { it.copy(starredIds = before) }
            message(e)
        }
    }

    /** Titel zu einer Playlist hinzufügen oder, ohne [playlist], eine neue mit [newName] anlegen. Liefert die Meldung für die Anzeige. */
    suspend fun addToPlaylist(trackIds: List<String>, playlist: ServerPlaylist?, newName: String = ""): UiText {
        val client = ServerAccess.client() ?: return UiText.Res(R.string.server_disabled)
        return try {
            if (playlist != null) client.addToPlaylist(playlist.id, trackIds) else client.createPlaylist(newName.trim(), trackIds)
            loadPlaylists()
            if (playlist != null) UiText.Res(R.string.playlist_added, playlist.name) else UiText.Res(R.string.playlist_created, newName.trim())
        } catch (e: kotlinx.coroutines.CancellationException) {
            throw e
        } catch (e: Exception) {
            message(e)
        }
    }

    /** Sender des Servers; leer, wenn er keine hat, die Abfrage nicht kennt oder nicht antwortet. */
    suspend fun radioStations(): List<RadioStation> {
        val client = ServerAccess.client() ?: return emptyList()
        return try {
            client.radioStations().mapNotNull { s -> serverStation(s, ServerAccess.coverUri(s.coverArt)?.toString().orEmpty()) }
        } catch (e: kotlinx.coroutines.CancellationException) {
            throw e
        } catch (_: Exception) {
            emptyList()
        }
    }

    suspend fun playlistSongs(playlist: ServerPlaylist): List<Song> {
        val client = ServerAccess.client() ?: throw SubsonicException(R.string.server_disabled)
        return client.playlist(playlist.id).map(ServerAccess::toSong)
    }

    suspend fun albumSongs(album: ServerAlbum): List<Song> {
        val client = ServerAccess.client() ?: throw SubsonicException(R.string.server_disabled)
        return client.album(album.id).map(ServerAccess::toSong)
    }

    companion object {
        /** Die Adresse bleibt, wie der Server sie nennt: ohne Zugangsdaten, und im eigenen Netz ist sie erlaubt. */
        internal fun serverStation(s: ServerStation, image: String): RadioStation? {
            val address = StreamAddress.parse(s.streamUrl) ?: return null
            return RadioStation(
                id = "server-${s.id}", name = RadioStation.cleanName(s.name).ifEmpty { address.host }, url = address.url,
                source = RadioStation.Source.SERVER, upgraded = address.upgraded, hls = address.isHls, homepage = webAddress(s.homepage), image = image,
            )
        }

        /** Meldung für die Oberfläche; Netzwerkfehler ohne Adresse. */
        fun message(e: Exception): UiText = when (e) {
            is SubsonicException -> e.text
            is java.net.UnknownHostException -> UiText.Res(R.string.server_not_found)
            is java.net.SocketTimeoutException -> UiText.Res(R.string.server_timeout)
            is javax.net.ssl.SSLException -> UiText.Res(R.string.server_ssl_failed)
            is java.io.IOException -> UiText.Res(R.string.server_connection_failed)
            else -> UiText.Res(R.string.server_unexpected_error)
        }
    }
}
