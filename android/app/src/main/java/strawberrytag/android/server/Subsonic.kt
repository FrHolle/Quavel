package strawberrytag.android.server

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import strawberrytag.android.BuildConfig
import strawberrytag.android.HasUiText
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.data.ImageData
import java.io.IOException
import java.net.HttpURLConnection
import java.net.URI
import java.net.URL
import java.net.URLEncoder
import java.security.MessageDigest
import java.security.SecureRandom
import strawberrytag.android.resume.WorkKey
import strawberrytag.android.server.sync.PlaylistMerge
import androidx.annotation.StringRes

/**
 * Zugangsdaten für einen Subsonic-kompatiblen Server (Funkwhale, Navidrome, Gonic, …).
 * [toString] verrät nur die Adresse, damit die Daten nicht versehentlich in Logs oder Fehlermeldungen landen.
 * [sendPassword]: Der Server kennt keine Token-Anmeldung und bekommt deshalb das Passwort selbst.
 */
class ServerCredentials(val url: String, val user: String, val password: String, val sendPassword: Boolean = false) {
    val complete: Boolean get() = url.isNotEmpty() && user.isNotEmpty() && password.isNotEmpty()
    override fun toString() = "ServerCredentials($url)"
}

data class ServerAlbum(
    val id: String,
    val name: String,
    val artist: String,
    val year: Int,
    val coverArt: String,
    val songCount: Int,
)

data class ServerTrack(
    val id: String,
    val title: String,
    val artist: String,
    val album: String,
    val albumId: String,
    val albumArtist: String,
    val genre: String,
    val track: Int,
    val disc: Int,
    val year: Int,
    val durationMs: Long,
    val coverArt: String,
    val suffix: String,
    val contentType: String,
    val bitrate: Int,
    /** Eigene Bewertung auf dem Server, 1 bis 5; 0 ohne. */
    val userRating: Int = 0,
    /** Zähler des Servers; -1, wenn er ihn nicht nennt. */
    val playCount: Int = -1,
    /** Zuletzt gehört laut Server; 0, wenn er es nicht nennt. */
    val playedMs: Long = 0,
)

/** Lesezeichen in einem Titel. [changedMs] ist der Zeitpunkt des Speicherns auf dem Server, 0 ohne Angabe. */
data class ServerBookmark(val track: ServerTrack, val positionMs: Long, val changedMs: Long, val comment: String)

data class ServerPlaylist(
    val id: String,
    val name: String,
    val songCount: Int,
    val durationMs: Long,
    val coverArt: String,
    val owner: String,
    /** Gehört einem anderen Benutzer oder wird vom Server selbst zusammengestellt. */
    val readOnly: Boolean = false,
)

/** Warteschlange auf dem Server, je Benutzer genau eine. */
data class ServerQueue(val tracks: List<ServerTrack>, val index: Int, val positionMs: Long, val changedMs: Long, val changedBy: String)

/** Sender, den der Server kennt. [streamUrl] zeigt auf den Sender selbst und bekommt nie Zugangsdaten. */
class ServerStation(val id: String, val name: String, val streamUrl: String, val homepage: String, val coverArt: String)

data class ServerSearch(val albums: List<ServerAlbum> = emptyList(), val tracks: List<ServerTrack> = emptyList())

/** Fehler des Servers oder der Verbindung. Die Meldung enthält nie Adresse mit Anfrage oder Zugangsdaten. */
class SubsonicException(override val text: UiText, val code: Int = -1) : IOException(), HasUiText {
    constructor(@StringRes id: Int, code: Int = -1) : this(UiText.Res(id), code)

    /** Ohne Verbindung oder mit abgelehnter Anmeldung scheitern auch alle anderen Anfragen. */
    val affectsAll: Boolean get() = code == -1 || code == 401 || code == 403 || code == 429 || code in 40..44
}

/**
 * Subsonic-API (https://www.subsonic.org/pages/api.jsp) mit Token-Anmeldung: Jede Anfrage bekommt ein neues zufälliges
 * Salt, gesendet werden nur `t = md5(Passwort + Salt)` und das Salt, nie das Passwort selbst.
 * Ausnahme sind Server ohne Token-Anmeldung (z. B. Nextcloud Music), siehe [connect].
 * Bei Funkwhale ist das Passwort das eigene „Subsonic-API-Passwort“ aus den Kontoeinstellungen, nicht das Kontopasswort.
 *
 * Nur HTTPS, Weiterleitungen werden nicht verfolgt (sie würden die Anmeldung an eine andere Adresse tragen),
 * Antworten sind in der Größe begrenzt.
 */
class SubsonicClient(private val credentials: ServerCredentials) {

    /**
     * Prüft Adresse und Anmeldung. Nicht über `ping`: Funkwhale beantwortet `ping` ohne Benutzernamen mit „ok“,
     * deshalb eine Abfrage, die immer eine Anmeldung verlangt.
     */
    suspend fun verify(): String =
        call("getAlbumList2", listOf("type" to "alphabeticalByName", "size" to "1")).optString("type")

    /** Alben alphabetisch, seitenweise (Funkwhale liefert höchstens 500 je Seite). */
    suspend fun albums(offset: Int, size: Int = PAGE_SIZE): List<ServerAlbum> {
        val json = call("getAlbumList2", listOf("type" to "alphabeticalByName", "size" to size.toString(), "offset" to offset.toString()))
        return parseAlbums(json.optJSONObject("albumList2")?.optJSONArray("album"))
    }

    /** Alle Alben; [onPage] bekommt nach jeder Seite den bisherigen Stand. Höchstens 40 Seiten (20 000 Alben), damit ein fehlerhafter Server keine Endlosschleife auslöst. */
    suspend fun allAlbums(onPage: (List<ServerAlbum>) -> Unit = {}): List<ServerAlbum> {
        val all = ArrayList<ServerAlbum>()
        for (page in 0 until 40) {
            val albums = albums(page * PAGE_SIZE)
            all += albums
            onPage(all.toList())
            if (albums.size < PAGE_SIZE) break
        }
        return all.distinctBy { it.id }
    }

    suspend fun album(id: String): List<ServerTrack> {
        val json = call("getAlbum", listOf("id" to id))
        return parseTracks(json.optJSONObject("album")?.optJSONArray("song"))
            .sortedWith(compareBy({ it.disc }, { it.track }, { it.title }))
    }

    suspend fun search(query: String): ServerSearch {
        val json = call("search3", listOf("query" to query, "artistCount" to "0", "albumCount" to "40", "songCount" to "100"))
        val result = json.optJSONObject("searchResult3") ?: return ServerSearch()
        return ServerSearch(parseAlbums(result.optJSONArray("album")), parseTracks(result.optJSONArray("song")))
    }

    /** Favoriten (bei Funkwhale nur Titel). */
    suspend fun starred(): List<ServerTrack> =
        parseTracks(call("getStarred2").optJSONObject("starred2")?.optJSONArray("song"))

    suspend fun setStarred(id: String, starred: Boolean) {
        call(if (starred) "star" else "unstar", listOf("id" to id))
    }

    /** Internetradio, das auf dem Server eingetragen ist (ab Subsonic 1.9.0). */
    suspend fun radioStations(): List<ServerStation> =
        parseStations(call("getInternetRadioStations").optJSONObject("internetRadioStations")?.optJSONArray("internetRadioStation"))

    suspend fun song(id: String): ServerTrack? =
        parseTracks(call("getSong", listOf("id" to id)).optJSONObject("song")?.let { JSONArray().put(it) }).firstOrNull()

    suspend fun bookmarks(): List<ServerBookmark> = parseBookmarks(call("getBookmarks").optJSONObject("bookmarks")?.optJSONArray("bookmark"))

    /** Setzt das Lesezeichen des Titels; je Titel gibt es nur eines. */
    suspend fun setBookmark(id: String, positionMs: Long, comment: String) {
        call("createBookmark", listOf("id" to id, "position" to positionMs.toString(), "comment" to comment))
    }

    suspend fun deleteBookmark(id: String) {
        call("deleteBookmark", listOf("id" to id))
    }

    /** Eigene Bewertung, 1 bis 5 ganze Sterne; 0 nimmt sie weg. */
    suspend fun setRating(id: String, stars: Int) {
        call("setRating", listOf("id" to id, "rating" to stars.toString()))
    }

    /** Ob der Server Bewertungen kennt. Die Anfrage nennt absichtlich keinen Titel und ändert deshalb nichts. */
    suspend fun checkRatings() {
        try {
            call("setRating")
        } catch (e: SubsonicException) {
            if (e.code != MISSING_PARAMETER) throw e
        }
    }

    suspend fun playlists(): List<ServerPlaylist> = playlistsOrNull().orEmpty()

    /** null, wenn die Antwort die Playlists gar nicht nennt; das heißt nicht, dass es keine gibt. */
    suspend fun playlistsOrNull(): List<ServerPlaylist>? =
        call("getPlaylists").optJSONObject("playlists")?.let { parsePlaylists(it.optJSONArray("playlist"), credentials.user) }

    suspend fun playlist(id: String): List<ServerTrack> = playlistContent(id).tracks

    /** [complete] fehlt, wenn die Playlist Einträge hat, die hier nicht vorkommen, z. B. Videos: Dann stimmen die Stellen nicht. */
    class PlaylistContent(val tracks: List<ServerTrack>, val complete: Boolean)

    suspend fun playlistContent(id: String): PlaylistContent {
        val entries = call("getPlaylist", listOf("id" to id)).optJSONObject("playlist")?.optJSONArray("entry")
        val tracks = parseTracks(entries)
        return PlaylistContent(tracks, tracks.size == (entries?.length() ?: 0))
    }

    suspend fun addToPlaylist(playlistId: String, songIds: List<String>) {
        songIds.chunked(PLAYLIST_PACKET).forEach { ids -> call("updatePlaylist", listOf("playlistId" to playlistId) + ids.map { "songIdToAdd" to it }) }
    }

    /** Entfernt die Einträge an den [indices]; absteigend, sonst verschieben sich die Stellen zwischen den Paketen. */
    private suspend fun removeFromPlaylist(playlistId: String, indices: List<Int>) {
        indices.sortedDescending().chunked(PLAYLIST_PACKET)
            .forEach { part -> call("updatePlaylist", listOf("playlistId" to playlistId) + part.map { "songIndexToRemove" to it.toString() }) }
    }

    /** Macht aus der Playlist mit [current] die mit dem kleinsten nötigen Eingriff geänderte. */
    suspend fun changePlaylist(playlistId: String, current: List<String>, change: PlaylistMerge.Change) {
        when (change) {
            PlaylistMerge.Change.None -> return
            is PlaylistMerge.Change.Append -> addToPlaylist(playlistId, change.ids)
            is PlaylistMerge.Change.Remove -> removeFromPlaylist(playlistId, change.indices)
            is PlaylistMerge.Change.Replace -> if (change.ids.size <= PLAYLIST_PACKET) {
                call("createPlaylist", listOf("playlistId" to playlistId) + change.ids.map { "songId" to it })
            } else {
                // Erst alles anhängen, dann das Alte entfernen: Bei einem Abbruch steht etwas doppelt, aber nichts fehlt.
                addToPlaylist(playlistId, change.ids)
                if (playlist(playlistId).map { it.id } != current + change.ids) throw SubsonicException(R.string.server_playlist_not_changed, PLAYLIST_REJECTED)
                removeFromPlaylist(playlistId, current.indices.toList())
            }
        }
    }

    suspend fun renamePlaylist(playlistId: String, name: String) {
        call("updatePlaylist", listOf("playlistId" to playlistId, "name" to name))
    }

    suspend fun deletePlaylist(playlistId: String) {
        call("deletePlaylist", listOf("id" to playlistId))
    }

    /** Ob der Server die Warteschlange nach Stelle statt nach Titel kennt (OpenSubsonic); andere Server kennen die Abfrage nicht. */
    suspend fun hasIndexedQueue(): Boolean = try {
        val list = call("getOpenSubsonicExtensions").optJSONArray("openSubsonicExtensions")
        list.objects().any { it.str("name") == "indexBasedQueue" }
    } catch (_: SubsonicException) {
        false
    }

    /** null, wenn auf dem Server keine Warteschlange liegt. */
    suspend fun queue(indexed: Boolean): ServerQueue? =
        parseQueue(if (indexed) call("getPlayQueueByIndex").optJSONObject("playQueueByIndex") else call("getPlayQueue").optJSONObject("playQueue"))

    suspend fun saveQueue(ids: List<String>, index: Int, positionMs: Long, indexed: Boolean) {
        val current = if (indexed) "currentIndex" to index.toString() else "current" to ids[index]
        call(if (indexed) "savePlayQueueByIndex" else "savePlayQueue", ids.map { "id" to it } + current + ("position" to positionMs.toString()))
    }

    suspend fun createPlaylist(name: String, songIds: List<String>) {
        call("createPlaylist", listOf("name" to name) + songIds.map { "songId" to it })
    }

    /**
     * Meldet einen Titel als gehört ([submission] true, mit Startzeit [timeMs]) oder als „läuft gerade“ (false).
     * Funkwhale zählt nur gehörte Titel, „läuft gerade“ beantwortet es ohne Wirkung.
     */
    suspend fun scrobble(id: String, timeMs: Long, submission: Boolean) {
        call("scrobble", listOf("id" to id, "time" to timeMs.toString(), "submission" to submission.toString()))
    }

    /** Cover als Bilddaten oder null, wenn der Server keines hat. */
    suspend fun coverArt(id: String, sizePx: Int): ByteArray? = withContext(Dispatchers.IO) {
        val conn = open(url("getCoverArt", listOf("id" to id, "size" to sizePx.toString())))
        try {
            when (val code = conn.responseCode) {
                200 -> {
                    // Fehler kommen bei Subsonic als JSON mit Status 200.
                    if (conn.contentType.orEmpty().startsWith("application/json") || conn.contentType.orEmpty().startsWith("text/")) return@withContext null
                    conn.inputStream.use { ImageData.readLimited(it) }
                }
                404 -> null
                else -> throw httpError(code)
            }
        } finally {
            conn.disconnect()
        }
    }

    /**
     * Adresse zum Abspielen. Nur im Player auflösen, nie speichern oder anzeigen: Sie enthält die Anmeldung.
     * Mit [maxBitRate] (kbps, > 0) wandelt der Server um, wenn die Datei mehr hat; 0 liefert das Original.
     */
    fun streamUrl(id: String, maxBitRate: Int = 0): String =
        url("stream", listOf("id" to id) + if (maxBitRate > 0) listOf("maxBitRate" to maxBitRate.toString()) else emptyList())

    private suspend fun call(endpoint: String, params: List<Pair<String, String>> = emptyList()): JSONObject = withContext(Dispatchers.IO) {
        // Lange Listen passen bei vielen Servern nicht in eine Adresse.
        val address = url(endpoint, params)
        val post = address.length > MAX_ADDRESS
        val conn = open(if (post) address.substringBefore('?') else address)
        val body = try {
            if (post) {
                conn.requestMethod = "POST"
                conn.doOutput = true
                conn.setRequestProperty("Content-Type", "application/x-www-form-urlencoded")
                conn.outputStream.use { it.write(address.substringAfter('?').toByteArray(Charsets.US_ASCII)) }
            }
            val code = conn.responseCode
            if (code != 200) throw httpError(code)
            conn.inputStream.use { ImageData.readLimited(it, MAX_JSON) }?.toString(Charsets.UTF_8)
                ?: throw SubsonicException(R.string.server_response_too_large)
        } finally {
            conn.disconnect()
        }
        parseResponse(body)
    }

    private fun open(url: String): HttpURLConnection {
        val u = URL(url)
        if (u.protocol != "https") throw SubsonicException(R.string.https_only)
        return (u.openConnection() as HttpURLConnection).apply {
            instanceFollowRedirects = false
            useCaches = false
            setRequestProperty("User-Agent", USER_AGENT)
            connectTimeout = 15000
            readTimeout = 30000
        }
    }

    internal fun url(endpoint: String, params: List<Pair<String, String>>): String =
        buildUrl(credentials, endpoint, params, randomSalt())

    companion object {
        const val PAGE_SIZE = 500
        private const val MAX_ADDRESS = 3_000

        /** Titel je Anfrage; manche Server begrenzen die Zahl. */
        internal const val PLAYLIST_PACKET = 200

        /** Der Server hat geantwortet, aber nicht getan, was er sollte; ein neuer Versuch hülfe nicht. Keine Nummer der API. */
        internal const val PLAYLIST_REJECTED = -2
        private const val MISSING_PARAMETER = 10
        private const val MAX_JSON = 16 * 1024 * 1024
        const val CLIENT_NAME = "Quavel-Android"

        /** Token-Anmeldung gibt es ab API 1.13.0. */
        const val API_VERSION = "1.13.0"
        private val USER_AGENT = "Quavel-Android/${BuildConfig.VERSION_NAME}"
        private val random = SecureRandom()

        private fun enc(s: String) = URLEncoder.encode(s, "UTF-8")

        internal fun randomSalt(): String {
            val bytes = ByteArray(16)
            random.nextBytes(bytes)
            return bytes.joinToString("") { "%02x".format(it) }
        }

        internal fun token(password: String, salt: String): String =
            MessageDigest.getInstance("MD5").digest((password + salt).toByteArray(Charsets.UTF_8)).joinToString("") { "%02x".format(it) }

        internal fun buildUrl(credentials: ServerCredentials, endpoint: String, params: List<Pair<String, String>>, salt: String): String = buildString {
            append(credentials.url).append("/rest/").append(endpoint)
            append("?u=").append(enc(credentials.user))
            if (credentials.sendPassword) {
                append("&p=enc:").append(credentials.password.toByteArray(Charsets.UTF_8).joinToString("") { "%02x".format(it) })
            } else {
                append("&t=").append(token(credentials.password, salt))
                append("&s=").append(salt)
            }
            append("&v=").append(API_VERSION)
            append("&c=").append(CLIENT_NAME)
            append("&f=json")
            for ((k, v) in params) append('&').append(enc(k)).append('=').append(enc(v))
        }

        /** Ergebnis von [connect]: Zugangsdaten mit der Anmeldung, die der Server annimmt, und die Art des Servers. */
        class Connection(val credentials: ServerCredentials, val type: String)

        /**
         * Prüft die Anmeldung beim Einrichten, zuerst immer mit Token. Nur wenn der Server diese Anmeldung ausdrücklich
         * nicht kennt (Fehler 41, bei OpenSubsonic auch 42), folgt ein zweiter Versuch mit dem Passwort selbst. Ein falsches
         * Passwort (40) und alle anderen Fehler lösen das nicht aus, und im laufenden Betrieb wechselt die Anmeldung nie.
         */
        suspend fun connect(
            credentials: ServerCredentials,
            verify: suspend (ServerCredentials) -> String = { SubsonicClient(it).verify() },
        ): Connection {
            val token = ServerCredentials(credentials.url, credentials.user, credentials.password)
            return try {
                Connection(token, verify(token))
            } catch (e: SubsonicException) {
                if (e.code != 41 && e.code != 42 || !credentials.url.startsWith("https://")) throw e
                val password = ServerCredentials(credentials.url, credentials.user, credentials.password, sendPassword = true)
                Connection(password, verify(password))
            }
        }

        /**
         * Eingegebene Adresse vereinheitlichen: ohne Schema wird HTTPS angenommen, `/rest` und `/` am Ende fallen weg.
         * Null, wenn die Adresse nicht HTTPS ist, Zugangsdaten, Anfrage oder Anker enthält.
         */
        fun normalizeServerUrl(input: String): String? {
            var s = input.trim()
            if (s.isEmpty()) return null
            if (!s.contains("://")) s = "https://$s"
            val uri = runCatching { URI(s) }.getOrNull() ?: return null
            if (!uri.scheme.equals("https", ignoreCase = true)) return null
            if (uri.host.isNullOrEmpty() || uri.rawUserInfo != null || uri.rawQuery != null || uri.rawFragment != null) return null
            var path = uri.rawPath.orEmpty().trimEnd('/')
            if (path.endsWith("/rest")) path = path.removeSuffix("/rest")
            val port = if (uri.port in 1..65535 && uri.port != 443) ":${uri.port}" else ""
            return "https://${uri.host.lowercase()}$port$path"
        }

        private fun httpError(code: Int) = when (code) {
            401, 403 -> SubsonicException(UiText.Res(R.string.server_login_refused, code), code)
            404 -> SubsonicException(R.string.server_no_api, code)
            // Funkwhale antwortet so, wenn die Subsonic-Schnittstelle auf dem Server ausgeschaltet ist.
            405 -> SubsonicException(R.string.server_api_off, code)
            in 300..399 -> SubsonicException(R.string.server_redirects, code)
            else -> SubsonicException(UiText.Res(R.string.server_http_error, code), code)
        }

        /** Prüft den Status der Antwort und liefert ihren Inhalt. */
        internal fun parseResponse(body: String): JSONObject {
            val root = runCatching { JSONObject(body) }.getOrNull()?.optJSONObject("subsonic-response")
                ?: throw SubsonicException(R.string.server_bad_response)
            if (root.optString("status") != "ok") {
                val error = root.optJSONObject("error")
                val code = error?.optInt("code", -1) ?: -1
                throw SubsonicException(
                    when (code) {
                        10 -> UiText.Res(R.string.server_request_incomplete)
                        20, 30 -> UiText.Res(R.string.server_version_mismatch)
                        40 -> UiText.Res(R.string.server_wrong_login)
                        41, 42 -> UiText.Res(R.string.server_no_token_login)
                        50 -> UiText.Res(R.string.server_no_permission)
                        70 -> UiText.Res(R.string.server_not_available)
                        // Die Meldung des Servers kann Eingaben wiederholen, deshalb gekürzt und ohne Steuerzeichen.
                        else -> UiText.Res(R.string.server_error, error?.optString("message").orEmpty().filter { !it.isISOControl() }.take(200))
                    },
                    code,
                )
            }
            return root
        }

        private fun JSONArray?.objects(): List<JSONObject> =
            if (this == null) emptyList() else (0 until length()).mapNotNull { optJSONObject(it) }

        private fun JSONObject.str(name: String) = if (isNull(name)) "" else optString(name).trim()

        internal fun parseAlbums(array: JSONArray?): List<ServerAlbum> = array.objects().mapNotNull { o ->
            val id = o.str("id").ifEmpty { return@mapNotNull null }
            ServerAlbum(
                id = id,
                name = o.str("name").ifEmpty { o.str("title") },
                artist = o.str("artist"),
                year = o.optInt("year", 0),
                coverArt = o.str("coverArt"),
                songCount = o.optInt("songCount", 0),
            )
        }

        /** Das Album zu Namen aus einem Werk-Schlüssel; ohne passenden Interpreten nur, wenn der Titel eindeutig ist. */
        internal fun matchAlbum(albums: List<ServerAlbum>, title: String, artist: String): ServerAlbum? {
            val sameTitle = albums.filter { WorkKey.normalizeKeyPart(it.name) == WorkKey.normalizeKeyPart(title) }
            return sameTitle.firstOrNull { WorkKey.normalizeKeyPart(it.artist) == WorkKey.normalizeKeyPart(artist) } ?: sameTitle.singleOrNull()
        }

        internal fun parseQueue(o: JSONObject?): ServerQueue? {
            val tracks = parseTracks(o?.optJSONArray("entry")).take(MAX_QUEUE)
            if (o == null || tracks.isEmpty()) return null
            val index = if (o.has("currentIndex")) o.optInt("currentIndex", 0) else tracks.indexOfFirst { it.id == o.str("current") }
            return ServerQueue(tracks, index.coerceIn(0, tracks.lastIndex), o.optLong("position", 0).coerceIn(0, MAX_POSITION_MS), parseTime(o.str("changed")), o.str("changedBy").take(60))
        }

        private const val MAX_QUEUE = 20_000

        internal fun parsePlaylists(array: JSONArray?, user: String = ""): List<ServerPlaylist> = array.objects().mapNotNull { o ->
            val id = o.str("id").ifEmpty { return@mapNotNull null }
            ServerPlaylist(
                id = id,
                name = o.str("name"),
                songCount = o.optInt("songCount", 0),
                durationMs = o.optLong("duration", 0) * 1000,
                coverArt = o.str("coverArt"),
                owner = o.str("owner"),
                readOnly = o.optBoolean("readonly") || (user.isNotEmpty() && o.str("owner").let { it.isNotEmpty() && !it.equals(user, ignoreCase = true) }),
            )
        }

        internal fun parseStations(array: JSONArray?): List<ServerStation> = array.objects().mapNotNull { o ->
            val id = o.str("id").ifEmpty { return@mapNotNull null }
            val url = o.str("streamUrl").ifEmpty { return@mapNotNull null }
            ServerStation(id, o.str("name"), url, o.str("homePageUrl").ifEmpty { o.str("homepageUrl") }, o.str("coverArt"))
        }

        internal fun parseTracks(array: JSONArray?): List<ServerTrack> = array.objects().mapNotNull { o ->
            val id = o.str("id").ifEmpty { return@mapNotNull null }
            if (o.optBoolean("isVideo", false)) return@mapNotNull null
            ServerTrack(
                id = id,
                title = o.str("title"),
                artist = o.str("artist"),
                album = o.str("album"),
                albumId = o.str("albumId"),
                albumArtist = o.str("displayAlbumArtist").ifEmpty { o.optJSONArray("albumArtists")?.optJSONObject(0)?.str("name").orEmpty() },
                genre = o.str("genre"),
                track = o.optInt("track", 0),
                disc = o.optInt("discNumber", 0),
                year = o.optInt("year", 0),
                durationMs = o.optLong("duration", 0) * 1000,
                coverArt = o.str("coverArt"),
                suffix = o.str("suffix"),
                contentType = o.str("contentType"),
                bitrate = o.optInt("bitRate", 0),
                userRating = o.optInt("userRating", 0).coerceIn(0, 5),
                playCount = o.optInt("playCount", -1),
                playedMs = parseTime(o.str("played")),
            )
        }

        internal fun parseBookmarks(array: JSONArray?): List<ServerBookmark> = array.objects().take(MAX_BOOKMARKS).mapNotNull { o ->
            val track = parseTracks(JSONArray().put(o.optJSONObject("entry") ?: return@mapNotNull null)).firstOrNull() ?: return@mapNotNull null
            val changed = parseTime(o.str("changed")).takeIf { it > 0 } ?: parseTime(o.str("created"))
            ServerBookmark(track, o.optLong("position", 0).coerceIn(0, MAX_POSITION_MS), changed, o.str("comment").take(200))
        }

        private const val MAX_BOOKMARKS = 20_000
        private const val MAX_POSITION_MS = 1_000_000_000_000L

        /** Zeit nach ISO 8601; ohne Zeitzone gilt UTC. 0, wenn sie fehlt oder nicht lesbar ist. */
        internal fun parseTime(text: String): Long =
            runCatching { java.time.OffsetDateTime.parse(text).toInstant().toEpochMilli() }
                .recoverCatching { java.time.LocalDateTime.parse(text).toInstant(java.time.ZoneOffset.UTC).toEpochMilli() }
                .getOrDefault(0L).coerceAtLeast(0)
    }
}
