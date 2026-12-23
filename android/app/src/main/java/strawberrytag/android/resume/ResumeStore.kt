package strawberrytag.android.resume

import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.asStateFlow
import strawberrytag.android.sync.SyncClock

/**
 * Lesezeichen der Hörwerke. Gleiche Regeln wie `src/resume/resumestore.cpp` am Desktop:
 * letzte Änderung gewinnt, Ablauf nur als Filter, Aufräumen nach Frist + Kulanz, höchstens [MAX_OPEN] offene.
 *
 * Schnittstelle für den Sync: [records], [applyRemote], [setClock], [committed].
 * Gespeichert wird über [persist] (siehe [ResumeFile]); die Klasse selbst kennt kein Android.
 */
class ResumeStore(
    private val persist: (List<ResumeRecord>, List<ResumeRecord>) -> Unit = { _, _ -> },
    private var now: () -> Long = { System.currentTimeMillis() },
    /** 32 zufällige Hex-Ziffern, einmal erzeugt, bleibt auf dem Gerät, wird nie synchronisiert. */
    var deviceId: String = newDeviceId(),
) {
    private val map = LinkedHashMap<String, ResumeRecord>()
    /** Stelle vor einem Sprung im Werk oder vor „Von vorn“, bleibt auf dem Gerät und wird nie abgeglichen. */
    private val previous = LinkedHashMap<String, ResumeRecord>()
    private var lastClockMs = 0L
    private var clockCounter = 0
    private var clock: () -> String = { localClock() }

    private val _visible = MutableStateFlow<List<ResumeRecord>>(emptyList())
    /** Offene, nicht abgelaufene Lesezeichen, neueste zuerst – für „Weiterhören“. */
    val visible: StateFlow<List<ResumeRecord>> = _visible.asStateFlow()

    private val _changes = MutableStateFlow(0)
    /** Zählt bei jeder Änderung hoch, auch wenn [visible] gleich bleibt (z. B. „Als gehört markieren“). */
    val changes: StateFlow<Int> = _changes.asStateFlow()

    private val _committed = MutableSharedFlow<ResumeRecord>(extraBufferCapacity = 16)
    /** Nur bei Pause, Stopp, Werkwechsel – das, was der Sync ins Journal schreibt. */
    val committed: SharedFlow<ResumeRecord> = _committed.asSharedFlow()

    @Synchronized fun records(): List<ResumeRecord> = map.values.toList()

    @Synchronized fun get(work: String): ResumeRecord? = map[work]

    /** Neuester Eintrag des Werks, auch wenn ein anderes Gerät ihn unter dem anderen Schlüssel gespeichert hat. */
    @Synchronized fun find(work: String, workAlt: String): ResumeRecord? =
        map.values.filter { it.isSameWork(work, workAlt) }.minWithOrNull(newerFirst)

    /** Vom Sync: ersetzt die lokale Uhr durch die Hybrid Logical Clock. */
    fun setClock(clock: () -> String) { this.clock = clock }

    fun setNow(now: () -> Long) { this.now = now }

    /** Aus der Datei geladene Einträge übernehmen. */
    @Synchronized fun load(records: List<ResumeRecord>, previousRecords: List<ResumeRecord> = emptyList()) {
        map.clear()
        previous.clear()
        previousRecords.filter { it.isValid }.forEach { previous[it.work] = it }
        for (r in records) {
            if (!r.isValid) continue
            val existing = map[r.work]
            if (existing == null || ResumeRecord.compareClock(r.t, existing.t) > 0) map[r.work] = r
            if (!isClockAhead(r)) lastClockMs = maxOf(lastClockMs, ResumeRecord.clockMs(r.t))
        }
        prune()
        publish()
    }

    /** Lokale Änderung mit neuem Zeitstempel; [commit] = journalwürdig (Pause, Stopp, Werkwechsel). */
    @Synchronized fun setLocal(record: ResumeRecord, commit: Boolean): ResumeRecord {
        val stored = record.copy(state = record.state.ifEmpty { ResumeRecord.STATE_IN_PROGRESS }, t = clock())
        map[stored.work] = stored
        if (!stored.isInProgress) previous.remove(stored.work)
        if (commit) prune()
        publish()
        if (commit) {
            save()
            _committed.tryEmit(stored)
        }
        return stored
    }

    @Synchronized fun previous(work: String): ResumeRecord? = previous[work]

    @Synchronized fun setPrevious(record: ResumeRecord) {
        if (!record.isValid) return
        previous[record.work] = record
        publish()
        save()
    }

    private fun save() = persist(map.values.toList(), previous.values.toList())

    /** Ob der Zeitstempel mehr als [SyncClock.MAX_DRIFT_MS] vor der Uhr liegt. */
    private fun isClockAhead(record: ResumeRecord) = ResumeRecord.clockMs(record.t) > now() + SyncClock.MAX_DRIFT_MS

    /** Vom Sync: übernimmt den Eintrag, wenn er neuer ist und nicht zu weit vor der Uhr liegt; true, wenn übernommen. */
    @Synchronized fun applyRemote(record: ResumeRecord): Boolean {
        if (!record.isValid || isClockAhead(record)) return false
        val existing = map[record.work]
        if (existing != null && !isClockAhead(existing) && ResumeRecord.compareClock(record.t, existing.t) <= 0) return false
        map[record.work] = record
        publish()
        save()
        return true
    }

    /** Regelmäßiges Speichern während der Wiedergabe (ohne Commit) auf die Platte bringen. */
    @Synchronized fun flush() = save()

    @Synchronized fun prune() {
        val nowMs = now()
        map.values.removeAll { it.isDroppable(nowMs, GRACE_DAYS) }
        val open = map.values.filter { it.isInProgress && !it.pinned }
        if (open.size > MAX_OPEN) {
            open.sortedWith(newerFirst).drop(MAX_OPEN).forEach { map.remove(it.work) }
        }
        previous.keys.removeAll { map[it]?.isInProgress != true }
    }

    private fun publish() {
        val nowMs = now()
        val works = HashSet<String>()
        val alts = HashSet<String>()
        _visible.value = map.values.sortedWith(newerFirst).filter { r ->
            // Ein neuerer Eintrag desselben Werks unter dem anderen Schlüssel ersetzt diesen, auch ein fertiger.
            val replaced = r.work in alts || (r.workAlt.isNotEmpty() && r.workAlt in works)
            works += r.work
            if (r.workAlt.isNotEmpty()) alts += r.workAlt
            !replaced && !r.isExpired(nowMs)
        }
        _changes.value++
    }

    private fun localClock(): String {
        val nowMs = now()
        if (nowMs > lastClockMs) {
            lastClockMs = nowMs
            clockCounter = 0
        } else {
            clockCounter++
        }
        return String.format(java.util.Locale.ROOT, "%013d-%04d-%s", lastClockMs, clockCounter, deviceId)
    }

    companion object {
        const val MAX_OPEN = 500
        const val GRACE_DAYS = 30

        fun newDeviceId(): String = java.util.UUID.randomUUID().toString().replace("-", "")

        private val newerFirst = Comparator<ResumeRecord> { a, b ->
            val c = ResumeRecord.compareClock(b.t, a.t)
            if (c != 0) c else a.work.compareTo(b.work)
        }
    }
}
