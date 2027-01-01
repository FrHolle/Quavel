package strawberrytag.android.analyzer

import android.content.Context
import android.content.SharedPreferences

/** Die Arten des Analyzers im Cover; bis auf die Balken nach den gleichnamigen am Desktop (`src/analyzer/`). */
enum class AnalyzerStyle(val key: String) {
    Off("off"), Bars("bars"), Blocks("blocks"), Boom("boom"), Turbine("turbine"), Sonogram("sonogram"),
    WaveRubber("waverubber"), RainbowCat("rainbow_cat"), RainbowComet("rainbow_comet");

    companion object {
        /** Die in den Einstellungen gewählte Art; `cover_analyzer` war früher nur ein Schalter. */
        fun chosen(prefs: SharedPreferences): AnalyzerStyle =
            stored(prefs.getString("cover_analyzer_style", null), enabled = prefs.getBoolean("cover_analyzer", true))

        fun chosen(context: Context): AnalyzerStyle = chosen(context.getSharedPreferences("strawberrytag", Context.MODE_PRIVATE))

        /** [enabled] ist der frühere Schalter, er gilt nur, solange keine Art gespeichert ist. */
        fun stored(key: String?, enabled: Boolean): AnalyzerStyle =
            entries.firstOrNull { it.key == key } ?: if (enabled) Bars else Off
    }
}
