package strawberrytag.android.resume

import android.content.Context
import kotlinx.coroutines.flow.MutableStateFlow

/** Offene Rückfrage; ohne Antwort geht es um [endsAtMs] (System.currentTimeMillis) an der gemerkten Stelle weiter. */
class ResumePrompt(
    val workTitle: String,
    val trackTitle: String,
    val positionMs: Long,
    val endsAtMs: Long,
    val onContinue: () -> Unit,
    val onRestart: () -> Unit,
)

/** Ein Lesezeichen-Speicher für die ganze App (Dienst, Oberfläche, später der Sync). */
object AppResume {
    private const val PREFS = "hoerpositionen"
    private const val KEY_DEVICE_ID = "device_id"
    private val validId = Regex("^[0-9a-f]{32}$")

    /** Geräte-ID der Lesezeichen-Uhr; der Sync übernimmt genau diese ID. */
    fun deviceId(context: Context): String {
        val prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        prefs.getString(KEY_DEVICE_ID, null)?.takeIf { validId.matches(it) }?.let { return it }
        return ResumeStore.newDeviceId().also { prefs.edit().putString(KEY_DEVICE_ID, it).apply() }
    }

    /** Der Sync vergibt eine neue, wenn die App-Daten kopiert wurden. */
    fun setDeviceId(context: Context, deviceId: String) =
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().putString(KEY_DEVICE_ID, deviceId).apply()

    /** Rückfrage „Weiter bei …?“, die gerade offen ist; der Tracker im Dienst setzt sie, die Oberfläche antwortet. */
    val prompt = MutableStateFlow<ResumePrompt?>(null)

    private const val KEY_ASK = "ask_before_resume"

    fun askBeforeResume(context: Context): Boolean =
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getBoolean(KEY_ASK, true)

    fun setAskBeforeResume(context: Context, ask: Boolean) =
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().putBoolean(KEY_ASK, ask).apply()

    /** Titel des laufenden Hörwerks, null bei Musik; für Geschwindigkeit und Zufall im Player. */
    val currentWork = MutableStateFlow<WorkInfo?>(null)

    @Volatile private var chosenUntilMs = 0L

    /** Der nächste Start ist schon entschieden („Weiterhören“, „Von vorn“, „Zurück zu Kapitel …“): nicht fragen, nicht springen. */
    fun choosePosition() { chosenUntilMs = System.currentTimeMillis() + 3_000 }

    fun takeChosenPosition(): Boolean = (System.currentTimeMillis() <= chosenUntilMs).also { chosenUntilMs = 0 }

    private const val KEY_ENABLED = "enabled"
    private const val KEY_MUSIC_NORMAL_SPEED = "music_normal_speed"
    private const val KEY_EXPIRY = "expiry_days_"
    private val kinds = listOf(ResumeRecord.KIND_AUDIOBOOK, ResumeRecord.KIND_DRAMA, ResumeRecord.KIND_PODCAST)

    private fun prefs(context: Context) = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)

    fun enabled(context: Context): Boolean = prefs(context).getBoolean(KEY_ENABLED, true)

    fun setEnabled(context: Context, enabled: Boolean) = prefs(context).edit().putBoolean(KEY_ENABLED, enabled).apply()

    /** Lieder in einem Hörbuch in normaler Geschwindigkeit spielen. */
    fun musicNormalSpeed(context: Context): Boolean = prefs(context).getBoolean(KEY_MUSIC_NORMAL_SPEED, true)

    fun setMusicNormalSpeed(context: Context, on: Boolean) = prefs(context).edit().putBoolean(KEY_MUSIC_NORMAL_SPEED, on).apply()

    /** Frist einer Art in Tagen, 0 = nie. */
    fun setExpiryDays(context: Context, kind: String, days: Int) {
        prefs(context).edit().putInt(KEY_EXPIRY + kind, days.coerceAtLeast(0)).apply()
        loadExpiryDays(context)
    }

    fun loadExpiryDays(context: Context) {
        val prefs = prefs(context)
        ResumeRecord.expiryDaysByKind = kinds.associateWith { prefs.getInt(KEY_EXPIRY + it, ResumeRecord.defaultExpiryDays(it)) }
    }

    @Volatile private var instance: ResumeStore? = null

    fun store(context: Context): ResumeStore = instance ?: synchronized(this) {
        instance ?: run {
            val app = context.applicationContext
            // Vor dem Laden, weil dabei schon abgelaufene Einträge wegfallen.
            loadExpiryDays(app)
            val file = ResumeFile(app)
            ResumeStore(persist = file::write, deviceId = deviceId(app)).also {
                val (records, previous) = file.read()
                it.load(records, previous)
                instance = it
            }
        }
    }
}
