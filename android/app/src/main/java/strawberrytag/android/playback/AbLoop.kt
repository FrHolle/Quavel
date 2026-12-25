package strawberrytag.android.playback

/**
 * Abschnitt des laufenden Titels, der zum Üben wiederholt wird, von A bis B. Gegenstück zu `src/core/abloop.cpp`.
 * Entscheidet nur, wann zurückgesprungen wird; [AbLoopPlayer] fragt während der Wiedergabe mit der aktuellen Stelle nach.
 */
class AbLoop {
    /** Anfang und Ende, null solange nicht gesetzt. Ein Ende gibt es nur mit einem Anfang. */
    var startMs: Long? = null
        private set
    var endMs: Long? = null
        private set

    /** Der Nutzer ist hinter das Ende gesprungen; der Titel läuft normal weiter. */
    private var left = false

    /** So viele gemeldete Stellen wird noch auf einen Sprung gewartet, 0 ohne Sprung. */
    private var seekingPositions = 0

    /** Ob am Ende zurückgesprungen wird. */
    val isActive: Boolean get() = endMs != null && !left

    /** Das Ende entfällt, wenn es nicht weit genug hinter dem neuen Anfang liegt. */
    fun setStart(positionMs: Long) {
        val start = positionMs.coerceAtLeast(0)
        startMs = start
        if (endMs?.let { it - start < MIN_LENGTH_MS } == true) endMs = null
        left = false
        seekingPositions = 0
    }

    /**
     * Ohne Anfang beginnt die Schleife am Titelanfang, ein Ende vor dem Anfang tauscht beide.
     * Gibt false zurück und ändert nichts, wenn die Schleife zu kurz wäre.
     */
    fun setEnd(positionMs: Long, durationMs: Long): Boolean {
        val other = startMs ?: 0
        val start = minOf(other, positionMs.coerceAtLeast(0))
        val end = maxOf(other, positionMs).coerceAtMost(durationMs - END_MARGIN_MS)
        if (end - start < MIN_LENGTH_MS) return false
        startMs = start
        endMs = end
        left = false
        seekingPositions = 0
        return true
    }

    fun clear() {
        startMs = null
        endMs = null
        left = false
        seekingPositions = 0
    }

    /** Die Wiedergabe geht an einer anderen Stelle weiter; hinter dem Ende ohne Rücksprung, bis sie wieder davor ist. */
    fun seeked(positionMs: Long) {
        val end = endMs ?: return
        left = positionMs >= end
        seekingPositions = if (left) 0 else MAX_SEEKING_POSITIONS
    }

    /** Ob das Ende erreicht ist und es am Anfang weitergehen muss. */
    fun shouldJump(positionMs: Long): Boolean {
        val end = endMs ?: return false
        if (left) return false
        if (positionMs < end) {
            seekingPositions = 0
            return false
        }
        // Springen ist asynchron: Eine Weile kann noch die Stelle von vorher gemeldet werden.
        if (seekingPositions > 0) {
            seekingPositions--
            return false
        }
        seekingPositions = MAX_SEEKING_POSITIONS
        return true
    }

    companion object {
        /** Kürzer ist meist ein Versehen, etwa doppelt getippt. */
        const val MIN_LENGTH_MS = 500L

        /** Abstand zum Titelende, damit der Rücksprung vor dem nächsten Titel kommt. */
        const val END_MARGIN_MS = 250L

        /** Danach gilt ein Sprung als erledigt oder verloren. */
        const val MAX_SEEKING_POSITIONS = 20
    }
}
