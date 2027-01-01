package strawberrytag.android.data

import android.Manifest
import android.annotation.SuppressLint
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import android.util.Log
import androidx.core.content.ContextCompat
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.async
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import strawberrytag.android.resume.AppWorks
import strawberrytag.android.sync.AppSync

/** Die Bibliothek für Oberfläche und Wiedergabedienst; Android Auto startet den Dienst auch, ohne dass die App offen ist. */
object AppLibrary {
    /** Eigener Scope: Ein begonnenes Einlesen läuft zu Ende, auch wenn die Oberfläche inzwischen geschlossen wurde. */
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    private val mutex = Mutex()

    /** Kennt nur den Kontext der ganzen App, siehe [load] und [ensureLoaded]. */
    @SuppressLint("StaticFieldLeak")
    private var library: MediaStoreLibrary? = null

    /** Ob die Bibliothek ganz gelesen wurde; [snapshot] kann vorher schon einen Vorab-Stand haben. */
    private var complete = false

    private val _snapshot = MutableStateFlow(LibrarySnapshot())
    val snapshot: StateFlow<LibrarySnapshot> = _snapshot.asStateFlow()

    val permission: String =
        if (Build.VERSION.SDK_INT >= 33) Manifest.permission.READ_MEDIA_AUDIO else Manifest.permission.READ_EXTERNAL_STORAGE

    fun canRead(context: Context): Boolean =
        ContextCompat.checkSelfPermission(context, permission) == PackageManager.PERMISSION_GRANTED

    /** Liest neu ein; die Titel in [changed] auf jeden Fall aus den Dateien. */
    suspend fun load(context: Context, changed: Set<Long> = emptySet()): LibrarySnapshot {
        val app = context.applicationContext
        return scope.async { mutex.withLock { read(app, changed) } }.await()
    }

    /** Liest die Bibliothek im Hintergrund ein, falls das in diesem Prozess noch nicht geschehen ist. */
    fun ensureLoaded(context: Context) {
        val app = context.applicationContext
        if (!canRead(app)) return
        scope.launch {
            mutex.withLock {
                if (!complete) runCatching { read(app, emptySet()) }.onFailure { Log.w("AppLibrary", "Bibliothek nicht lesbar", it) }
            }
        }
    }

    private suspend fun read(app: Context, changed: Set<Long>): LibrarySnapshot {
        val source = library ?: MediaStoreLibrary(app).also { library = it }
        // Vorab nur für die Anzeige: Die Schlüssel der Hörwerke brauchen die Tags aus den Dateien.
        val snap = source.load(changed) { preview -> if (!_snapshot.value.loaded) _snapshot.value = preview }
        AppWorks.setLibrary(app, snap.songs)
        AppSync.libraryRead(snap.songs)
        PlaylistStore.get(app).refresh(snap.songs)
        _snapshot.value = snap
        complete = true
        return snap
    }
}
