package strawberrytag.android.sync

import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.flatMapLatest
import kotlinx.coroutines.flow.map
import strawberrytag.android.UiText

/** Bewertungen und Zähler: `titles-0` bis `titles-f` im Sync-Ordner. Nach dem Einschalten wird erst nur gelesen, bis [confirm] aufgerufen wird. */
class TitleSyncModule(
    /** null, bis die Bibliothek eingelesen ist. */
    private val store: StateFlow<TitleStore?>,
    private val ratings: () -> Boolean,
    private val plays: () -> Boolean,
    private val elapsedMs: () -> Long = { System.nanoTime() / 1_000_000 },
) : SyncModule {
    private val stamps = HashMap<String, SyncDir.Entry>()
    /** Eigene Dateien, die so im Ordner liegen: Hash des Inhalts und Stand der Datei. Erspart es, sie bei jedem Lauf zu lesen. */
    private val checked = HashMap<String, Pair<String, SyncDir.Entry>>()
    @Volatile private var lastWriteMs: Long? = null

    private val _preview = MutableStateFlow<TitleStore.Preview?>(null)
    /** Wartet auf die Bestätigung. */
    val preview: StateFlow<TitleStore.Preview?> = _preview.asStateFlow()

    override val enabled get() = ratings() || plays()
    override val usesSongs get() = true

    /** Jeder gehörte Titel ändert eine Datei, die das Sync-Programm dann überträgt; deshalb höchstens alle 5 Minuten. */
    @OptIn(ExperimentalCoroutinesApi::class)
    override val changed: Flow<Long> = store.filterNotNull().flatMapLatest { it.edited }.map {
        maxOf(WRITE_DELAY_MS, lastWriteMs?.let { last -> WRITE_INTERVAL_MS - (elapsedMs() - last) } ?: 0)
    }

    /** [TitleStore] stellt sie, sobald er geladen ist. */
    override fun attach(clock: SyncClock) = Unit

    override fun deviceIdChanged(deviceId: String) {
        stamps.clear()
        checked.clear()
        store.value?.deviceIdChanged(deviceId)
    }

    fun optionsChanged() {
        _preview.value = null
    }

    fun confirm() {
        val preview = _preview.value ?: return
        _preview.value = null
        store.value?.confirm(preview)
    }

    override fun run(folder: SyncFolder, context: SyncModule.Context, library: SyncModule.Library?): SyncModule.Result {
        val store = store.value ?: return SyncModule.Result()
        val state = library?.state ?: return SyncModule.Result()
        val errors = mutableListOf<UiText>()
        var applied = 0
        for (file in SyncDocument.readOthers(folder, context.deviceId, context.identity, TitleStats.fileNames, TitleStats.FORMAT, TitleStats.VERSION, stamps)) {
            file.error?.let { errors += it }
            val records = (file.document?.content?.get("records") as? List<*> ?: continue)
                .mapNotNull { (it as? Map<*, *>)?.let(TitleRecord::fromMap) }.filter { TitleStats.fileName(it.uid) == file.name }
            store.takeIn(file.deviceId, records)
            applied += records.size
        }
        if (applied > 0) store.songsChanged()
        _preview.value = store.preview(ratings(), plays())
        val copied = !write(folder, context, state, store)
        return SyncModule.Result(applied, errors.distinct(), profileCopied = copied)
    }

    /** false, wenn die App-Daten kopiert wurden. */
    private fun write(folder: SyncFolder, context: SyncModule.Context, state: SyncState, store: TitleStore): Boolean {
        val withRatings = store.ratingsJoined
        val withPlays = store.playsJoined
        if (!withRatings && !withPlays) return true
        val records = store.ownRecords().groupBy { TitleStats.fileName(it.uid) }
        val existing = folder.deviceFiles(context.deviceId)
        for (name in TitleStats.fileNames) {
            // Was ausgeschaltet wurde, bleibt, wie es zuletzt geschrieben wurde, damit die anderen es nicht verlieren.
            val frozen = if ((withRatings && !ratings()) || (withPlays && !plays())) written(folder, context, name) else emptyMap()
            val own = records[name].orEmpty().associateBy { it.uid }
            val list = (own.keys + frozen.keys).sorted().mapNotNull { uid ->
                val now = own[uid]
                val before = frozen[uid]
                TitleRecord(
                    uid, (now ?: before!!).song,
                    if (!withRatings) null else if (ratings()) now?.rating else before?.rating,
                    if (!withPlays) null else if (plays()) now?.plays else before?.plays,
                ).takeIf { it.rating != null || it.plays != null }
            }
            if (list.isEmpty() && name !in existing) continue
            val content = linkedMapOf("kind" to "phone", "records" to list.map { it.toMap() })
            val hash = SyncDocument.contentHash(content)
            val entry = existing[name]
            if (entry != null && checked[name] == hash to entry) continue
            val document = SyncDocument(name, TitleStats.FORMAT, state.reserveSeq(name, hash), content)
            when (document.writeOwn(folder, context.deviceId, context.identity, context.app)) {
                SyncDocument.WriteResult.COPIED -> return false
                SyncDocument.WriteResult.WRITTEN -> lastWriteMs = elapsedMs()
                SyncDocument.WriteResult.UNCHANGED -> if (entry != null && entry.size >= 0 && entry.modifiedMs > 0) checked[name] = hash to entry
            }
        }
        return true
    }

    private fun written(folder: SyncFolder, context: SyncModule.Context, name: String): Map<String, TitleRecord> {
        val data = folder.readDeviceFile(context.deviceId, name, context.identity) ?: return emptyMap()
        val document = try {
            SyncDocument.decode(data, context.deviceId, name, TitleStats.FORMAT, TitleStats.VERSION)
        } catch (e: SyncTooNewException) {
            throw e
        } catch (e: SyncException) {
            return emptyMap()
        }
        return (document.content["records"] as? List<*>).orEmpty().mapNotNull { (it as? Map<*, *>)?.let(TitleRecord::fromMap) }.associateBy { it.uid }
    }

    private companion object {
        const val WRITE_DELAY_MS = 60_000L
        const val WRITE_INTERVAL_MS = 5 * 60_000L
    }
}
