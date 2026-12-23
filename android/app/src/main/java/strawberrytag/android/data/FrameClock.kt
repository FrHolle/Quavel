package strawberrytag.android.data

/** Zeitplan der Einzelbilder: Die Dekodierzeit verlängert die Anzeige nicht, nach einer Pause wird nichts nachgeholt. */
class FrameClock {
    private var due = 0L

    /** Zeitpunkt des nächsten Bildes, wenn das Dekodieren des jetzigen um [startedAt] begann und es [durationMs] zu sehen ist. */
    fun next(startedAt: Long, durationMs: Int): Long {
        if (startedAt - due > durationMs) due = startedAt
        due += durationMs
        return due
    }

    companion object {
        /** Wie am Desktop: Fehlerhafte Animationen dürfen den Prozessor nicht dauernd beschäftigen. */
        fun limit(durationMs: Long): Int = durationMs.coerceIn(20, 60_000).toInt()
    }
}

/** Reihenfolge der Einzelbilder über alle Wiederholungen; [plays] 0 heißt endlos. */
class FrameOrder(private val count: Int, private val plays: Int) {
    private var played = 0
    private var next = 0

    val finished: Boolean get() = plays in 1..played

    fun take(): Int {
        val index = next++
        if (next == count) {
            next = 0
            if (plays > 0) played++
        }
        return index
    }
}
