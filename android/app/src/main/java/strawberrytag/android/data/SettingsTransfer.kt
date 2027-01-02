package strawberrytag.android.data

import android.content.Context
import android.net.Uri
import androidx.annotation.StringRes
import androidx.core.content.edit
import java.io.ByteArrayOutputStream
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONObject
import strawberrytag.android.BuildConfig
import strawberrytag.android.R
import strawberrytag.android.TextException
import strawberrytag.android.analyzer.AnalyzerStyle
import strawberrytag.android.playback.ReplayGainMode
import strawberrytag.android.playback.ReplayGainSettings
import strawberrytag.android.radio.RadioList
import strawberrytag.android.radio.RadioSettings
import strawberrytag.android.radio.RadioStore
import strawberrytag.android.resume.AppResume
import strawberrytag.android.resume.AppWorks
import strawberrytag.android.resume.ResumeRecord
import strawberrytag.android.resume.WorkMarks
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.tagging.TagActions
import strawberrytag.android.tagging.TagFormat
import strawberrytag.android.ui.theme.ThemeMode

/** Prüft einen Wert und gibt ihn bereinigt zurück, null = ungültig. */
private typealias Check = (Any) -> Any?

/**
 * Einstellungen als JSON-Datei speichern und wieder einlesen.
 *
 * Übertragen wird nur, was in [ENTRIES] steht. Nicht dabei sind Zugangsdaten und Schalter des Servers, der AcoustID-Schlüssel,
 * der Sync-Ordner, die Geräte-ID und die Hörpositionen: Sie sind geheim oder gelten nur auf einem Gerät. Sender und Favoriten des
 * Webradios kommen nur auf Wunsch dazu, weil eigene Adressen Zugangsschlüssel enthalten können. Eine Datei kann deshalb
 * weder einen Server eintragen noch gespeicherte Zugangsdaten umlenken. Zugegriffen wird nur auf die eine Datei, die in der
 * Auswahl des Systems bestimmt wurde.
 */
object SettingsTransfer {
    private const val FORMAT = "quavel-android-settings"
    private const val VERSION = 1
    internal const val MAX_BYTES = 4 * 1024 * 1024

    private const val APP = "strawberrytag"
    private const val SPOKEN = "hoerpositionen"
    private const val SERVER = "server"
    private const val RADIO = "radio"
    private val STORES = listOf(APP, SPOKEN, SERVER)

    /** Zuletzt benutzte Muster der Konverter, je Konverter ein Schlüssel. */
    private val RECENT = Regex("recent_[a-z0-9_]{1,40}")

    class ImportError(@StringRes id: Int) : TextException(id)

    /** Geprüfter Inhalt einer Datei: Werte je Einstellungsdatei der App. */
    class Content(val appVersion: String, val values: Map<String, Map<String, Any>>, val stations: RadioList = RadioList())

    private val bool: Check = { it as? Boolean }
    private fun text(check: (String) -> String?): Check = { (it as? String)?.let(check) }
    private fun number(check: (Int) -> Boolean): Check = { (it as? Int)?.takeIf(check) }

    private val ENTRIES: Map<String, Map<String, Check>> = mapOf(
        APP to mapOf(
            "action_groups" to text { json -> json.takeIf { TagActions.groupsFromJson(it) != null } },
            "filename_characters" to text { key -> key.takeIf { k -> TagFormat.FilenameCharacters.entries.any { it.key == k } } },
            "spinning_disc" to bool,
            "lock_screen_player" to bool,
            "cover_analyzer_style" to text { key -> key.takeIf { k -> AnalyzerStyle.entries.any { it.key == k } } },
            // Früherer Schalter, gilt, solange keine Art gewählt ist.
            "cover_analyzer" to bool,
            "cover_colors" to bool,
            ReplayGainSettings.KEY_MODE to text { key -> key.takeIf { k -> ReplayGainMode.entries.any { it.key == k } } },
            ReplayGainSettings.KEY_PREAMP to number { it in ReplayGainSettings.PREAMPS },
            RadioSettings.KEY_REPORT_STARTS to bool,
            "theme" to text { key -> key.takeIf { k -> ThemeMode.entries.any { it.key == k } } },
            "song_sort" to text { name -> name.takeIf { n -> SongSort.entries.any { it.name == n } } },
            "album_sort" to text { name -> name.takeIf { n -> AlbumSort.entries.any { it.name == n } } },
        ),
        SPOKEN to mapOf(
            "enabled" to bool,
            "ask_before_resume" to bool,
            "music_normal_speed" to bool,
            "genres" to text { it },
            "marks" to text { WorkMarks.fromJson(it).toJson() },
        ) + listOf(ResumeRecord.KIND_AUDIOBOOK, ResumeRecord.KIND_DRAMA, ResumeRecord.KIND_PODCAST)
            .associate { "expiry_days_$it" to number { days -> days in 0..36_500 } },
        SERVER to mapOf(
            "scrobble" to bool,
            "quality_wifi" to number { it in ServerAccess.QUALITIES },
            "quality_mobile" to number { it in ServerAccess.QUALITIES },
        ),
    )

    private fun check(store: String, key: String): Check? =
        ENTRIES[store]?.get(key) ?: if (store == APP && RECENT.matches(key)) text { it } else null

    /** Inhalt der Datei aus den gespeicherten Werten; alles Unbekannte und Geheime bleibt weg. */
    fun build(stored: Map<String, Map<String, *>>, appVersion: String, stations: RadioList = RadioList()): String {
        val settings = JSONObject()
        for (store in STORES) {
            val values = JSONObject()
            for ((key, value) in stored[store].orEmpty()) {
                val checked = value?.let { check(store, key)?.invoke(it) } ?: continue
                values.put(key, checked)
            }
            settings.put(store, values)
        }
        return JSONObject().put("format", FORMAT).put("version", VERSION).put("app_version", appVersion).put("settings", settings)
            .apply { if (stations.saved.isNotEmpty()) put(RADIO, JSONObject(stations.toJson())) }.toString(2)
    }

    /** Liest und prüft eine Datei. Unbekannte Einträge und ungültige Werte fallen weg. */
    fun parse(data: ByteArray): Content {
        if (data.size > MAX_BYTES) throw ImportError(R.string.transfer_too_large)
        val root = runCatching { JSONObject(String(data, Charsets.UTF_8).removePrefix("\uFEFF")) }.getOrNull()
        val settings = root?.optJSONObject("settings")
        if (root == null || settings == null || root.optString("format") != FORMAT) throw ImportError(R.string.transfer_not_settings)
        val version = root.optInt("version")
        if (version > VERSION) throw ImportError(R.string.transfer_too_new)
        if (version < 1) throw ImportError(R.string.transfer_not_settings)
        val values = STORES.associateWith { store ->
            val o = settings.optJSONObject(store) ?: JSONObject()
            buildMap {
                for (key in o.keys()) check(store, key)?.invoke(o.get(key))?.let { put(key, it) }
            }
        }
        // Der Text erscheint in der Rückfrage, deshalb nur kurz und ohne Sonderzeichen.
        val appVersion = root.optString("app_version").filter { it.isLetterOrDigit() || it in ".-" }.take(20)
        val stations = root.optJSONObject(RADIO)?.let { runCatching { RadioList.fromJson(it.toString()) }.getOrNull() } ?: RadioList()
        return Content(appVersion.ifEmpty { "?" }, values, stations)
    }

    /** Übertragbare Einstellungen, die gerade gespeichert sind, in der Datei aber fehlen: Sie gehen auf die Vorgabe zurück. */
    fun keysToReset(store: String, stored: Set<String>, content: Content): Set<String> =
        stored.filterTo(HashSet()) { check(store, it) != null && it !in content.values[store].orEmpty() }

    suspend fun export(context: Context, uri: Uri, withStations: Boolean) = withContext(Dispatchers.IO) {
        val stations = if (withStations) RadioStore.get(context).awaitRead() else RadioList()
        val json = build(STORES.associateWith { context.getSharedPreferences(it, Context.MODE_PRIVATE).all }, BuildConfig.VERSION_NAME, stations)
        val out = context.contentResolver.openOutputStream(uri, "wt") ?: throw ImportError(R.string.transfer_not_writable)
        out.use { it.write(json.toByteArray()) }
    }

    suspend fun read(context: Context, uri: Uri): Content = withContext(Dispatchers.IO) {
        val input = context.contentResolver.openInputStream(uri) ?: throw ImportError(R.string.transfer_unreadable)
        // Etwas mehr als erlaubt lesen, damit zu große Dateien auffallen, ohne ganz im Speicher zu landen.
        parse(input.use {
            val out = ByteArrayOutputStream()
            val buffer = ByteArray(64 * 1024)
            while (out.size() <= MAX_BYTES) {
                val n = it.read(buffer)
                if (n < 0) break
                out.write(buffer, 0, n)
            }
            out.toByteArray()
        })
    }

    /** Ersetzt die übertragbaren Einstellungen und lädt neu, was die App davon im Speicher hält. */
    fun apply(context: Context, content: Content) {
        for (store in STORES) {
            val sp = context.getSharedPreferences(store, Context.MODE_PRIVATE)
            sp.edit {
                keysToReset(store, sp.all.keys, content).forEach { remove(it) }
                for ((key, value) in content.values[store].orEmpty()) when (value) {
                    is Boolean -> putBoolean(key, value)
                    is Int -> putInt(key, value)
                    is String -> putString(key, value)
                }
            }
        }
        // Sender kommen dazu, vorhandene gehen nicht verloren.
        RadioStore.get(context).restore(content.stations)
        AppResume.loadExpiryDays(context)
        AppWorks.reload(context)
        ReplayGainSettings.load(context)
    }
}
