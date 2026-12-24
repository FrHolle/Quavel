package strawberrytag.android.sync

import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.resume.ResumeStore

/** Ein Sync-Lauf und die Uhr des Lesezeichen-Speichers, ohne Android (siehe docs/sync-format-v1.md, „Sync run“). */
object SyncRun {

    class Result(val applied: Int, val wrote: Boolean, val errors: List<UiText>, val clockAhead: Boolean)

    /** Ersetzt die Uhr des Speichers durch [clock], die nach dem neuesten plausiblen Zeitstempel weiterläuft. */
    fun attachClock(store: ResumeStore, clock: SyncClock) {
        for (record in store.records()) {
            val t = SyncTimestamp.parse(record.t) ?: continue
            if (t.ms <= clock.wallMs + SyncClock.MAX_DRIFT_MS) clock.restore(SyncTimestamp(t.ms, t.counter, clock.deviceId))
        }
        store.setClock { clock.now().toString() }
    }

    /**
     * Einträge der anderen Geräte übernehmen (letzte Änderung gewinnt), dann die eigene Datei schreiben.
     * [adaptExtra] wandelt unbekannte Felder für den Speicher um (auf dem Gerät in org.json-Werte).
     */
    fun run(
        store: ResumeStore,
        clock: SyncClock,
        folder: SyncFolder,
        identity: ByteArray?,
        app: String,
        adaptExtra: (Any?) -> Any? = { it },
    ): Result {
        val nowMs = clock.wallMs
        var applied = 0
        var ahead = false
        val errors = mutableListOf<UiText>()
        for (device in folder.readOtherDevices(store.deviceId, identity)) {
            device.error?.let { errors += UiText.Res(R.string.sync_device_error, device.deviceId.take(8), it) }
            for (record in device.records) {
                // Was der Speicher ohnehin gleich wieder wegwerfen würde, gar nicht erst übernehmen.
                if (record.isDroppable(nowMs, ResumeStore.GRACE_DAYS)) continue
                val t = SyncTimestamp.parse(record.t) ?: continue
                if (!clock.observe(t)) {
                    ahead = true
                    continue
                }
                val adapted = if (record.extra.isEmpty()) record else record.copy(extra = record.extra.mapValues { adaptExtra(it.value) })
                if (store.applyRemote(adapted)) applied++
            }
        }
        val wrote = folder.writeOwnDevice(store.deviceId, store.records(), identity, app)
        return Result(applied, wrote, errors, ahead)
    }
}
