package strawberrytag.android.tagging

/**
 * Rückgängig und Wiederholen für den Tag-Editor. Das Tippen in einem Feld gilt sofort,
 * zählt aber bis zur nächsten anderen Änderung als ein einziger Schritt.
 */
class EditHistory<T : Any> {
    private val undo = ArrayDeque<T>()
    private val redo = ArrayDeque<T>()
    private var typingField: String? = null
    private var typingBase: T? = null

    val canUndo: Boolean get() = undo.isNotEmpty()
    val canRedo: Boolean get() = redo.isNotEmpty()

    /** Eine abgeschlossene Änderung; [before] ist der Stand davor. */
    fun record(before: T) {
        endTyping()
        redo.clear()
        push(before)
    }

    /** Eine Eingabe in [field]: [compute] rechnet immer mit dem Stand vor dem Tippen, damit Zwischenstände nichts überschreiben. */
    fun type(field: String, current: T, compute: (T) -> T): T {
        if (typingField != field) {
            typingField = field
            typingBase = current
        }
        val base = typingBase ?: current
        val after = compute(base)
        if (undo.lastOrNull() === base) undo.removeLast()
        if (after != current) redo.clear()
        if (after != base) push(base)
        return after
    }

    /** Nimmt das laufende Tippen in [field] zurück; null, wenn dort nicht zuletzt getippt wurde. */
    fun cancelTyping(field: String): T? {
        val base = typingBase?.takeIf { typingField == field } ?: return null
        if (undo.lastOrNull() === base) undo.removeLast()
        endTyping()
        return base
    }

    fun undo(current: T): T? {
        endTyping()
        val before = undo.removeLastOrNull() ?: return null
        redo.addLast(current)
        return before
    }

    fun redo(current: T): T? {
        endTyping()
        val next = redo.removeLastOrNull() ?: return null
        undo.addLast(current)
        return next
    }

    fun clear() {
        endTyping()
        undo.clear()
        redo.clear()
    }

    private fun push(state: T) {
        undo.addLast(state)
        if (undo.size > MAX) undo.removeFirst()
    }

    private fun endTyping() {
        typingField = null
        typingBase = null
    }

    private companion object {
        const val MAX = 100
    }
}
