package strawberrytag.android.server

import android.content.Context
import android.graphics.Bitmap
import android.net.ConnectivityManager
import android.net.Uri
import androidx.core.content.edit
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.withContext
import strawberrytag.android.data.ImageData
import strawberrytag.android.data.SecretStore
import strawberrytag.android.data.Song
import strawberrytag.android.resume.WorkInput
import strawberrytag.android.resume.WorkKey

/**
 * Anbindung an einen eigenen Subsonic-kompatiblen Server (z. B. Funkwhale). Aus, bis man sie in den Einstellungen einschaltet.
 *
 * Adresse, Benutzername und Passwort liegen nur verschlüsselt im [SecretStore] (Schlüssel im Android-Keystore, nicht
 * sicherbar, nicht übertragbar). Titel in Warteschlange, Widget und Medien-Sitzung tragen nur `strawberrytag-server://`-Adressen
 * mit der ID des Titels; die Adresse mit Anmeldung entsteht erst beim Abspielen im Player und wird nirgends gespeichert.
 */
object ServerAccess {
    const val SCHEME = "strawberrytag-server"
    private const val TRACK = "track"
    private const val COVER = "cover"

    private const val PREFS = "server"
    private const val KEY_ENABLED = "enabled"
    private const val KEY_TYPE = "type"
    private const val KEY_SEND_PASSWORD = "send_password"
    private const val KEY_SCROBBLE = "scrobble"
    private const val KEY_QUALITY_WIFI = "quality_wifi"
    private const val KEY_QUALITY_MOBILE = "quality_mobile"
    private const val SECRET_URL = "server_url"
    private const val SECRET_USER = "server_user"
    private const val SECRET_PASSWORD = "server_password"

    @Volatile
    private var appContext: Context? = null
    private val _changes = MutableStateFlow(0)

    /** Zählt jede Änderung an der Anbindung: eingerichtet, ausgeschaltet, gelöscht. */
    val changes: StateFlow<Int> = _changes.asStateFlow()

    private fun changed() {
        ServerFavorites.clear()
        _changes.update { it + 1 }
    }

    private val secrets by lazy { SecretStore(requireNotNull(appContext)) }

    fun init(context: Context) {
        if (appContext == null) appContext = context.applicationContext
    }

    private fun prefs() = requireNotNull(appContext).getSharedPreferences(PREFS, Context.MODE_PRIVATE)

    val enabled: Boolean get() = appContext != null && prefs().getBoolean(KEY_ENABLED, false) && credentials().complete

    fun credentials(): ServerCredentials =
        ServerCredentials(secrets.get(SECRET_URL), secrets.get(SECRET_USER), secrets.get(SECRET_PASSWORD), prefs().getBoolean(KEY_SEND_PASSWORD, false))

    /** Client für den eingerichteten Server oder null, wenn die Anbindung aus ist. */
    fun client(): SubsonicClient? = if (enabled) SubsonicClient(credentials()) else null

    /** Art des Servers laut seiner Antwort (`type`, z. B. „funkwhale“), für das Quellen-Symbol. */
    fun sourceName(): String {
        val type = appContext?.let { prefs().getString(KEY_TYPE, null) }.orEmpty()
        return when (type.lowercase()) {
            "" -> "Server"
            "funkwhale" -> "Funkwhale"
            "navidrome" -> "Navidrome"
            "gonic" -> "Gonic"
            "airsonic", "airsonic-advanced" -> "Airsonic"
            "ampache" -> "Ampache"
            "subsonic" -> "Subsonic"
            // Unbekannte Namen nur gekürzt und ohne Steuerzeichen anzeigen, sie kommen vom Server.
            else -> type.filter { it.isLetterOrDigit() || it == '-' || it == ' ' }.take(24).replaceFirstChar { it.uppercase() }.ifEmpty { "Server" }
        }
    }

    /** Speichert geprüfte Zugangsdaten und schaltet die Anbindung ein. */
    fun save(credentials: ServerCredentials, type: String = "") {
        secrets.set(SECRET_URL, credentials.url)
        secrets.set(SECRET_USER, credentials.user)
        secrets.set(SECRET_PASSWORD, credentials.password)
        prefs().edit { putBoolean(KEY_ENABLED, true); putString(KEY_TYPE, type); putBoolean(KEY_SEND_PASSWORD, credentials.sendPassword) }
        covers.evictAll()
        foundAlbums.clear()
        changed()
    }

    // --- Streaming-Qualität ---

    /** Wählbare Höchst-Bitraten in kbps; 0 = Original, ohne Umwandlung auf dem Server. */
    val QUALITIES = listOf(0, 320, 256, 192, 128, 96, 64)

    var qualityWifi: Int
        get() = prefs().getInt(KEY_QUALITY_WIFI, 0)
        set(v) = prefs().edit { putInt(KEY_QUALITY_WIFI, v) }

    var qualityMobile: Int
        get() = prefs().getInt(KEY_QUALITY_MOBILE, 128)
        set(v) = prefs().edit { putInt(KEY_QUALITY_MOBILE, v) }

    /** Höchst-Bitrate für den nächsten Titel: Mobile Daten und andere getaktete Netze zählen als „mobil“. */
    fun currentMaxBitRate(): Int {
        val context = appContext ?: return 0
        val cm = context.getSystemService(ConnectivityManager::class.java)
        val metered = cm?.isActiveNetworkMetered ?: true
        return if (metered) qualityMobile else qualityWifi
    }

    /** Gehörte Titel an den Server melden (Scrobbeln); aus, wie am Desktop. */
    var scrobble: Boolean
        get() = prefs().getBoolean(KEY_SCROBBLE, false)
        set(v) = prefs().edit { putBoolean(KEY_SCROBBLE, v) }

    fun disable() {
        prefs().edit { putBoolean(KEY_ENABLED, false) }
        changed()
    }

    /** Ausschalten und alle Zugangsdaten vom Gerät löschen. */
    fun forget() {
        prefs().edit { putBoolean(KEY_ENABLED, false); remove(KEY_SEND_PASSWORD) }
        secrets.set(SECRET_URL, "")
        secrets.set(SECRET_USER, "")
        secrets.set(SECRET_PASSWORD, "")
        covers.evictAll()
        foundAlbums.clear()
        changed()
    }

    // --- Adressen ohne Zugangsdaten ---

    /** [original]: immer ohne Umwandlung abspielen, damit sich im Titel springen lässt (Hörwerke). */
    fun trackUri(id: String, coverArt: String, original: Boolean = false): Uri = Uri.Builder().scheme(SCHEME).authority(TRACK)
        .appendQueryParameter("id", id)
        .apply { if (coverArt.isNotEmpty()) appendQueryParameter("cover", coverArt) }
        .apply { if (original) appendQueryParameter("original", "1") }
        .build()

    fun wantsOriginal(uri: Uri): Boolean = uri.scheme == SCHEME && uri.getQueryParameter("original") == "1"

    fun coverUri(coverArt: String): Uri? =
        coverArt.takeIf { it.isNotEmpty() }?.let { Uri.Builder().scheme(SCHEME).authority(COVER).appendQueryParameter("id", it).build() }

    fun isServerUri(uri: Uri?): Boolean = uri?.scheme == SCHEME

    fun trackId(uri: Uri): String? = uri.takeIf { it.scheme == SCHEME && it.authority == TRACK }?.getQueryParameter("id")

    /** Cover-ID aus einer Titel- oder Cover-Adresse. */
    fun coverId(uri: Uri): String? = when {
        uri.scheme != SCHEME -> null
        uri.authority == TRACK -> uri.getQueryParameter("cover")
        uri.authority == COVER -> uri.getQueryParameter("id")
        else -> null
    }

    // --- Cover, nur im Speicher ---

    private val covers = object : android.util.LruCache<String, Bitmap>(24 * 1024 * 1024) {
        override fun sizeOf(key: String, value: Bitmap) = value.allocationByteCount
    }

    suspend fun cover(uri: Uri, sizePx: Int): Bitmap? {
        val id = coverId(uri) ?: return null
        // Gerundet, damit verschiedene Größen in der Oberfläche nicht jeweils einen eigenen Abruf auslösen.
        val size = if (sizePx <= 160) 160 else if (sizePx <= 512) 512 else 1024
        val key = "$id@$size"
        covers.get(key)?.let { return it }
        val client = client() ?: return null
        val data = runCatching { client.coverArt(id, size) }.getOrNull() ?: return null
        return ImageData.decode(data, size)?.also { covers.put(key, it) }
    }

    // --- Album zu einem Hörwerk ohne Dateien ---

    /** Schon gesuchte Alben, auch erfolglos; Fehler werden nicht gemerkt und später erneut versucht. */
    private val foundAlbums = java.util.concurrent.ConcurrentHashMap<Pair<String, String>, java.util.Optional<ServerAlbum>>()

    suspend fun findAlbum(title: String, artist: String): ServerAlbum? = withContext(Dispatchers.IO) {
        if (title.isEmpty()) return@withContext null
        val client = client() ?: return@withContext null
        val key = title to artist
        foundAlbums[key]?.let { return@withContext it.orElse(null) }
        val albums = try {
            client.search(title).albums
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            return@withContext null
        }
        SubsonicClient.matchAlbum(albums, title, artist).also { foundAlbums[key] = java.util.Optional.ofNullable(it) }
    }

    // --- Titel als Song ---

    fun toSong(t: ServerTrack): Song {
        // Hörbücher, Hörspiele und Podcasts wie lokale Dateien erkennen (gleiche Regeln wie am Desktop, damit die Schlüssel
        // der Hörpositionen beim Abgleich zusammenpassen). Umgewandelte Datenströme lassen sich oft nicht durchsuchen,
        // deshalb kommen Hörwerke immer im Original, sonst ginge das Weiterhören an der gemerkten Stelle nicht.
        val spoken = WorkKey.detectKind(
            WorkInput(
                title = t.title, album = t.album, albumArtist = t.albumArtist, artist = t.artist, genre = t.genre,
                track = t.track, disc = t.disc, durationMs = t.durationMs, fileName = fileName(t), folder = "",
            ),
        ).isNotEmpty()
        return toSong(t, spoken)
    }

    private fun fileName(t: ServerTrack) = t.title.ifBlank { t.id } + if (t.suffix.isNotEmpty()) ".${t.suffix}" else ""

    private fun toSong(t: ServerTrack, spoken: Boolean): Song = Song(
        id = localId(t.id),
        uri = trackUri(t.id, t.coverArt, original = spoken),
        title = t.title.ifBlank { t.id },
        artist = t.artist,
        album = t.album,
        albumArtist = t.albumArtist,
        albumId = localId("album:" + t.albumId),
        genre = t.genre,
        composer = "",
        track = t.track,
        disc = t.disc,
        year = t.year,
        durationMs = t.durationMs,
        displayName = fileName(t),
        relativePath = "",
        mimeType = t.contentType,
        bitrate = t.bitrate,
        dateAdded = 0,
    )

    /**
     * Stabile, negative ID für Titel vom Server (FNV-1a über die Server-ID), damit sie sich nie mit
     * MediaStore-IDs (positiv) überschneiden und an der Media-ID erkennbar sind.
     */
    fun localId(serverId: String): Long {
        var h = -0x340d631b7bdddcdbL
        for (b in serverId.toByteArray(Charsets.UTF_8)) {
            h = h xor (b.toLong() and 0xff)
            h *= 0x100000001b3L
        }
        return -(h and Long.MAX_VALUE) - 1
    }
}

val Song.isServer: Boolean get() = ServerAccess.isServerUri(uri)
