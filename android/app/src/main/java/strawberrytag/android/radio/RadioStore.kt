package strawberrytag.android.radio

import android.annotation.SuppressLint
import android.content.Context
import android.net.Uri
import android.util.AtomicFile
import android.util.Log
import java.io.File
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import strawberrytag.android.data.ImageData

/** Eigene Sender und Favoriten in `radio.json` im App-Speicher. Jede Änderung wird sofort geschrieben. */
class RadioStore private constructor(private val context: Context) {
    private val file = AtomicFile(File(context.filesDir, FILE_NAME))
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val writing = Mutex()
    private var read = false
    private val _stations = MutableStateFlow(RadioList())
    val stations: StateFlow<RadioList> = _stations.asStateFlow()

    init {
        scope.launch { change { it } }
    }

    /** Wartet, bis die Datei gelesen ist; vorher ist [stations] leer. */
    suspend fun awaitRead(): RadioList = withContext(Dispatchers.IO) { change { it }; _stations.value }

    fun setFavorite(station: RadioStation, favorite: Boolean) = change { it.withFavorite(station, favorite) }

    fun saveOwn(station: RadioStation) = change { it.withOwn(station) }

    /** Liefert, wie viele Sender neu dazukamen. */
    suspend fun import(stations: List<RadioStation>): Int = withContext(Dispatchers.IO) {
        var added = 0
        change { old -> old.withImported(stations).also { added = it.saved.size - old.saved.size } }
        added
    }

    /** Siehe [RadioList.withBackup]. */
    fun restore(backup: RadioList) = change { it.withBackup(backup) }

    /** Alle Einträge einer Datei zur Auswahl. */
    suspend fun readFile(source: Uri): List<StationFile.Entry> = withContext(Dispatchers.IO) {
        val data = try {
            val input = context.contentResolver.openInputStream(source) ?: throw RadioException(RadioException.Reason.NOT_FOUND)
            input.use { ImageData.readLimited(it, MAX_IMPORT_BYTES) }
        } catch (e: RadioException) {
            throw e
        } catch (_: Exception) {
            throw RadioException(RadioException.Reason.NOT_FOUND)
        } ?: throw RadioException(RadioException.Reason.TOO_LARGE)
        StationFile.read(data).distinctBy { it.address.url }.take(RadioList.MAX)
    }

    suspend fun export(target: Uri) = withContext(Dispatchers.IO) {
        val text = StationFile.write(awaitRead().saved.map { it.station })
        val out = context.contentResolver.openOutputStream(target, "wt") ?: throw RadioException(RadioException.Reason.NOT_WRITABLE)
        out.use { it.write(text.toByteArray(Charsets.UTF_8)) }
    }

    fun delete(id: String) = change { it.without(id) }

    private fun change(edit: (RadioList) -> RadioList) {
        synchronized(this) {
            readOnce()
            val new = edit(_stations.value)
            if (new == _stations.value) return
            _stations.value = new
        }
        scope.launch { writing.withLock { write(_stations.value) } }
    }

    private fun readOnce() {
        if (read) return
        read = true
        try {
            if (file.baseFile.exists()) _stations.value = RadioList.fromJson(String(file.readFully(), Charsets.UTF_8))
        } catch (e: Exception) {
            // Nur die Art des Fehlers: Die Meldung kann Teile der Datei und damit Adressen enthalten.
            Log.w(TAG, "Sender nicht lesbar: ${e.javaClass.simpleName}")
            // Zur Seite legen statt überschreiben.
            runCatching { file.baseFile.copyTo(File(context.filesDir, "$FILE_NAME.defekt"), overwrite = true) }
        }
    }

    private fun write(list: RadioList) {
        val out = try { file.startWrite() } catch (e: Exception) { Log.w(TAG, "Sender nicht schreibbar: ${e.javaClass.simpleName}"); return }
        try {
            out.write(list.toJson().toByteArray(Charsets.UTF_8))
            file.finishWrite(out)
        } catch (e: Exception) {
            file.failWrite(out)
            Log.w(TAG, "Sender nicht schreibbar: ${e.javaClass.simpleName}")
        }
    }

    companion object {
        private const val TAG = "RadioStore"
        private const val MAX_IMPORT_BYTES = 1024 * 1024
        private const val FILE_NAME = "radio.json"

        /** Kennt nur den Kontext der ganzen App. */
        @SuppressLint("StaticFieldLeak")
        @Volatile private var instance: RadioStore? = null

        /** Einer für Oberfläche, Player und Android Auto. */
        fun get(context: Context): RadioStore = instance ?: synchronized(this) {
            instance ?: RadioStore(context.applicationContext).also { instance = it }
        }
    }
}
