package strawberrytag.android.playback

import android.os.SystemClock
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.launch

/**
 * Pausiert die Wiedergabe nach einer Zeit. Läuft im [PlaybackService], damit der Timer auch gilt, wenn die App geschlossen ist.
 * [endsAt] ist das Ende nach [now], für die Anzeige der Restzeit; null ohne Timer. Alles auf dem Thread des Players aufrufen.
 */
class SleepTimer(
    private val scope: CoroutineScope,
    private val endsAt: MutableStateFlow<Long?>,
    private val pause: () -> Unit,
    /** Läuft auch weiter, während das Gerät schläft. */
    private val now: () -> Long = SystemClock::elapsedRealtime,
) {
    private var job: Job? = null

    fun start(minutes: Int) {
        job?.cancel()
        val end = now() + minutes * 60_000L
        endsAt.value = end
        job = scope.launch {
            // In kurzen Schritten: `delay` steht still, solange das Gerät schläft.
            while (now() < end) delay((end - now()).coerceIn(1, STEP_MS))
            endsAt.value = null
            pause()
        }
    }

    fun stop() {
        job?.cancel()
        job = null
        endsAt.value = null
    }

    private companion object {
        const val STEP_MS = 1_000L
    }
}

/** Restzeit bis [endsAt], auf ganze Sekunden aufgerundet, damit die Anzeige mit der vollen Zeit beginnt; null ohne Timer. */
fun sleepLeft(endsAt: Long?, now: Long): Long? = endsAt?.let { (it - now).coerceAtLeast(0) }?.let { (it + 999) / 1000 * 1000 }
