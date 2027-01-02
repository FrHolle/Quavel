package strawberrytag.android.radio

import android.content.Context
import androidx.core.content.edit

/** Einstellungen für Webradio; übertragen werden sie mit `SettingsTransfer`. */
object RadioSettings {
    const val KEY_REPORT_STARTS = "radio_report_starts"

    private fun prefs(context: Context) = context.getSharedPreferences("strawberrytag", Context.MODE_PRIVATE)

    /** Ob ein gestarteter Sender aus dem Verzeichnis dort gezählt wird. */
    fun reportStarts(context: Context): Boolean = prefs(context).getBoolean(KEY_REPORT_STARTS, true)

    fun setReportStarts(context: Context, on: Boolean) = prefs(context).edit { putBoolean(KEY_REPORT_STARTS, on) }
}
