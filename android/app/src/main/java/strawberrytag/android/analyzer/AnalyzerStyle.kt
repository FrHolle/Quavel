package strawberrytag.android.analyzer

/** Die Arten des Analyzers im Cover; bis auf die Balken nach den gleichnamigen am Desktop (`src/analyzer/`). */
enum class AnalyzerStyle(val key: String) {
    Off("off"), Bars("bars"), Blocks("blocks"), Boom("boom"), Turbine("turbine"), Sonogram("sonogram"),
    WaveRubber("waverubber"), RainbowCat("rainbow_cat"), RainbowComet("rainbow_comet");

    companion object {
        /** [enabled] ist der frühere Schalter, er gilt nur, solange keine Art gespeichert ist. */
        fun stored(key: String?, enabled: Boolean): AnalyzerStyle =
            entries.firstOrNull { it.key == key } ?: if (enabled) Bars else Off
    }
}
