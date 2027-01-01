package strawberrytag.android.sync

import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.map
import strawberrytag.android.resume.ResumeStore

/** Die Hörpositionen: `resume.json` im Sync-Ordner. */
class ResumeSyncModule(private val store: ResumeStore, private val adaptExtra: (Any?) -> Any? = { it }) : SyncModule {
    private lateinit var clock: SyncClock

    override val enabled get() = true
    override val changed: Flow<Long> = store.committed.map { COMMIT_DELAY_MS }

    override fun attach(clock: SyncClock) {
        this.clock = clock
        SyncRun.attachClock(store, clock)
    }

    override fun deviceIdChanged(deviceId: String) {
        store.deviceId = deviceId
    }

    override fun run(folder: SyncFolder, context: SyncModule.Context, library: SyncModule.Library?): SyncModule.Result {
        val result = SyncRun.run(store, clock, folder, context.identity, context.app, adaptExtra)
        return SyncModule.Result(result.applied, result.errors, result.clockAhead)
    }

    private companion object {
        const val COMMIT_DELAY_MS = 10_000L
    }
}
