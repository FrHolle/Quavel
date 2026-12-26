package strawberrytag.android.data

import android.content.Context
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
import org.json.JSONObject

/**
 * Wann ein Musiktitel zuletzt lief, für die Sortierung „Zuletzt gehört“: ID der Mediathek und Zeit in Millisekunden.
 * `zuletzt_gehoert.json` im App-Speicher; die IDs gelten nur auf diesem Gerät, deshalb wird die Datei weder gesichert
 * noch übertragen (siehe `data_extraction_rules.xml`).
 */
class PlayHistory private constructor(context: Context) {
    private val file = AtomicFile(File(context.filesDir, FILE_NAME))
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val _played = MutableStateFlow(read())
    val played: StateFlow<Map<Long, Long>> = _played.asStateFlow()

    /** Auf dem Hauptthread aufrufen; geschrieben wird im Hintergrund. */
    fun mark(songId: Long, timeMs: Long = System.currentTimeMillis()) {
        _played.value = _played.value.withPlayed(songId, timeMs)
        scope.launch { write() }
    }

    private fun read(): Map<Long, Long> = try {
        if (!file.baseFile.exists()) emptyMap() else fromJson(String(file.readFully(), Charsets.UTF_8))
    } catch (e: Exception) {
        Log.w(TAG, "Zuletzt gehörte Titel nicht lesbar", e)
        emptyMap()
    }

    @Synchronized private fun write() {
        val out = try { file.startWrite() } catch (e: Exception) { Log.w(TAG, "Zuletzt gehörte Titel nicht schreibbar", e); return }
        try {
            out.write(toJson(_played.value).toByteArray(Charsets.UTF_8))
            file.finishWrite(out)
        } catch (e: Exception) {
            file.failWrite(out)
            Log.w(TAG, "Zuletzt gehörte Titel nicht schreibbar", e)
        }
    }

    companion object {
        private const val TAG = "PlayHistory"
        private const val FILE_NAME = "zuletzt_gehoert.json"
        private const val MAX_SONGS = 5_000

        @Volatile private var instance: PlayHistory? = null

        /** Eine für die ganze App: Der Dienst trägt ein, die Oberfläche zeigt an. */
        fun get(context: Context): PlayHistory = instance ?: synchronized(this) {
            instance ?: PlayHistory(context.applicationContext).also { instance = it }
        }

        /** Mit dem neuen Eintrag; über [max] Titeln fallen die ältesten heraus. */
        internal fun Map<Long, Long>.withPlayed(songId: Long, timeMs: Long, max: Int = MAX_SONGS): Map<Long, Long> {
            val all = this + (songId to timeMs)
            return if (all.size <= max) all else all.entries.sortedByDescending { it.value }.take(max).associate { it.key to it.value }
        }

        internal fun toJson(played: Map<Long, Long>): String =
            JSONObject().put("version", 1).put("played", JSONObject(played.mapKeys { it.key.toString() })).toString()

        internal fun fromJson(json: String): Map<Long, Long> {
            val songs = JSONObject(json).optJSONObject("played") ?: return emptyMap()
            return songs.keys().asSequence().mapNotNull { key ->
                val time = songs.optLong(key)
                key.toLongOrNull()?.takeIf { time > 0 }?.let { it to time }
            }.toMap()
        }
    }
}
