package strawberrytag.android

import android.app.Application
import android.content.Context
import androidx.core.content.edit
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import strawberrytag.android.data.AlbumSort
import strawberrytag.android.data.Artwork
import strawberrytag.android.data.LibrarySnapshot
import strawberrytag.android.data.MediaStoreLibrary
import strawberrytag.android.data.SecretStore
import strawberrytag.android.data.Song
import strawberrytag.android.data.SongSort
import strawberrytag.android.playback.PlayerConnection
import strawberrytag.android.resume.AppWorks
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.server.ServerLibrary
import strawberrytag.android.sync.AppSync
import strawberrytag.android.tagging.TagActions
import strawberrytag.android.tagging.TagFormat

/** Einstellungen, nur auf dem Gerät (keine Cloud-Sicherung, siehe data_extraction_rules.xml). */
class Prefs(private val context: Context) {
    private val sp = context.getSharedPreferences("strawberrytag", Context.MODE_PRIVATE)

    var actionGroups: List<TagActions.Group>
        get() = sp.getString("action_groups", null)?.let(TagActions::groupsFromJson) ?: TagActions.defaultGroups(context.resources::getString)
        set(value) = sp.edit { putString("action_groups", TagActions.groupsToJson(value)) }

    /** Ersatz für Zeichen, die in Dateinamen nicht erlaubt sind. */
    var filenameCharacters: TagFormat.FilenameCharacters
        get() = TagFormat.FilenameCharacters.fromKey(sp.getString("filename_characters", null))
        set(value) = sp.edit { putString("filename_characters", value.key) }

    fun recent(key: String, defaults: List<String>): List<String> =
        sp.getString("recent_$key", null)?.split('\n')?.filter { it.isNotBlank() } ?: defaults

    fun remember(key: String, value: String, defaults: List<String>) {
        if (value.isBlank()) return
        val list = (listOf(value) + recent(key, defaults).filter { it != value }).take(10)
        sp.edit { putString("recent_$key", list.joinToString("\n")) }
    }

    private val secrets = SecretStore(context).also { store ->
        // Vorabversion: Schlüssel lag im Klartext in den Einstellungen.
        sp.getString("acoustid_key", null)?.let { store.set("acoustid_key", it.trim()); sp.edit { remove("acoustid_key") } }
    }

    /**
     * Eigener AcoustID-Anwendungsschlüssel (kostenlos auf acoustid.org), wie in den Desktop-Einstellungen.
     * Verschlüsselt mit einem Schlüssel aus dem Android-Keystore, nicht in den normalen Einstellungen.
     */
    var acoustIdKey: String
        get() = secrets.get("acoustid_key")
        set(v) = secrets.set("acoustid_key", v.trim())

    var spinningDisc: Boolean
        get() = sp.getBoolean("spinning_disc", false)
        set(v) = sp.edit { putBoolean("spinning_disc", v) }

    var coverColors: Boolean
        get() = sp.getBoolean("cover_colors", true)
        set(v) = sp.edit { putBoolean("cover_colors", v) }

    var songSort: SongSort
        get() = sp.getString("song_sort", null).let { name -> SongSort.entries.firstOrNull { it.name == name } } ?: SongSort.Name
        set(v) = sp.edit { putString("song_sort", v.name) }

    var albumSort: AlbumSort
        get() = sp.getString("album_sort", null).let { name -> AlbumSort.entries.firstOrNull { it.name == name } } ?: AlbumSort.Name
        set(v) = sp.edit { putString("album_sort", v.name) }
}

class AppModel(app: Application) : AndroidViewModel(app) {
    val prefs = Prefs(app).also { ServerAccess.init(app) }
    private val library = MediaStoreLibrary(app)

    private val _snapshot = MutableStateFlow(LibrarySnapshot())
    val snapshot: StateFlow<LibrarySnapshot> = _snapshot.asStateFlow()

    private val _loading = MutableStateFlow(false)
    val loading: StateFlow<Boolean> = _loading.asStateFlow()

    val player = PlayerConnection(app, viewModelScope)

    /** Eigener Subsonic-/Funkwhale-Server, nur wenn in den Einstellungen eingeschaltet. */
    val server = ServerLibrary(viewModelScope)

    init {
        AppSync.start(app)
    }

    fun reload(afterSave: List<Song> = emptyList()) {
        viewModelScope.launch {
            _loading.value = true
            // Der MediaStore liest geschriebene Dateien kurz danach neu ein.
            if (afterSave.isNotEmpty()) delay(1200)
            // Vorab nur für die Anzeige: Die Schlüssel der Hörwerke brauchen die Tags aus den Dateien.
            val snap = library.load(afterSave.map { it.id }.toSet()) { preview -> if (!_snapshot.value.loaded) _snapshot.value = preview }
            withContext(Dispatchers.Default) { AppWorks.setLibrary(getApplication(), snap.songs) }
            _snapshot.value = snap
            _loading.value = false
            if (afterSave.isNotEmpty()) {
                val ids = afterSave.map { it.id }.toSet()
                player.refresh(snap.songs.filter { it.id in ids })
                Artwork.refresh(afterSave.map { it.uri })
            }
        }
    }

    fun songById(id: String): Song? = id.toLongOrNull()?.let { l -> _snapshot.value.songs.firstOrNull { it.id == l } }

    override fun onCleared() {
        player.release()
    }
}
