package strawberrytag.android

/**
 * Merkt sich, ob das „Öffnen mit“, mit dem die Oberfläche gestartet wurde, schon ausgeführt ist.
 * Android liefert denselben Intent nach dem Drehen, nach dem Wiederherstellen und beim Start aus den letzten Apps erneut.
 * [saved] ist der gespeicherte Stand, null beim ersten Start.
 */
class OpenOnce(saved: Boolean?, fromHistory: Boolean) {
    var done = saved ?: fromHistory
        private set

    /** Die Berechtigung ist da: true, wenn der Intent vom Start jetzt auszuführen ist. */
    fun takeStart(): Boolean = !done.also { done = true }

    /** Ein neues „Öffnen mit“ wurde ausgeführt und löst das vom Start ab. */
    fun replaced() {
        done = true
    }
}
