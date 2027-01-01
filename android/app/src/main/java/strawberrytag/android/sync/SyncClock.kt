package strawberrytag.android.sync

import java.util.Locale

/** Zeitstempel `<ms, 13 Ziffern>-<Zähler, mindestens 4 Ziffern>-<Geräte-ID>`, siehe docs/sync-format-v1.md. */
data class SyncTimestamp(val ms: Long, val counter: Long, val device: String) : Comparable<SyncTimestamp> {

    override fun compareTo(other: SyncTimestamp): Int {
        if (ms != other.ms) return ms.compareTo(other.ms)
        if (counter != other.counter) return counter.compareTo(other.counter)
        return device.compareTo(other.device)
    }

    override fun toString(): String = String.format(Locale.ROOT, "%013d-%04d-%s", ms, counter, device)

    companion object {
        const val MAX_COUNTER = 999_999_999L
        private val pattern = Regex("^([0-9]{13})-([0-9]{4,9})-([0-9a-f]{32})$")

        fun parse(text: String): SyncTimestamp? {
            val m = pattern.matchEntire(text) ?: return null
            return SyncTimestamp(m.groupValues[1].toLong(), m.groupValues[2].toLong(), m.groupValues[3])
        }
    }
}

/**
 * Hybrid Logical Clock: läuft mit der Uhr des Geräts, aber nie rückwärts, und nach jedem gelesenen Zeitstempel weiter.
 * Gleiche Regeln wie `src/sync/synchlc.cpp`.
 */
class SyncClock(deviceId: String, private val wallClock: () -> Long = System::currentTimeMillis) {
    var deviceId = deviceId
        private set
    private var lastMs = 0L
    private var lastCounter = 0L

    val wallMs: Long get() = wallClock()

    @Synchronized fun now(): SyncTimestamp {
        val wall = wallClock()
        if (wall > lastMs) {
            lastMs = wall
            lastCounter = 0
        } else if (lastCounter < SyncTimestamp.MAX_COUNTER) {
            lastCounter++
        } else {
            lastMs++
            lastCounter = 0
        }
        return SyncTimestamp(lastMs, lastCounter, deviceId)
    }

    /** Neue Geräte-ID, wenn die App-Daten kopiert wurden; die Zeit läuft weiter. */
    @Synchronized fun changeDeviceId(deviceId: String) {
        this.deviceId = deviceId
    }

    /** Zeitstempel eines anderen Geräts gesehen; false, wenn er mehr als 24 Stunden vorgeht (dann bleibt die Uhr). */
    @Synchronized fun observe(t: SyncTimestamp): Boolean {
        if (t.ms > wallClock() + MAX_DRIFT_MS) return false
        restoreLocked(t)
        return true
    }

    /** Beim Start: nach dem neuesten bekannten Zeitstempel weiterlaufen. */
    @Synchronized fun restore(t: SyncTimestamp) = restoreLocked(t)

    private fun restoreLocked(t: SyncTimestamp) {
        if (t.ms > lastMs || (t.ms == lastMs && t.counter > lastCounter)) {
            lastMs = t.ms
            lastCounter = t.counter
        }
    }

    companion object {
        const val MAX_DRIFT_MS = 24L * 60 * 60 * 1000
        private val idPattern = Regex("^[0-9a-f]{32}$")

        fun isValidDeviceId(id: String) = idPattern.matches(id)
    }
}
