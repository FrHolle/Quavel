package strawberrytag.android.sync

import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.flatMapLatest
import kotlinx.coroutines.flow.map
import strawberrytag.android.R
import strawberrytag.android.UiText

/**
 * Tag-Änderungen: `tags` und `tags-ack` im Sync-Ordner (docs/sync-tags-format-v1.md). Hier wird nie eine Musikdatei geändert; was die anderen
 * Geräte anbieten, steht in [remote] und wartet auf den Nutzer.
 */
class TagSyncModule(
    /** null, bis die Bibliothek eingelesen ist. */
    private val store: StateFlow<TagChangeStore?>,
    private val isEnabled: () -> Boolean,
    /** Holt vor dem Schreiben festgehaltene Änderungen ab. */
    private val absorb: (TagChangeStore) -> Unit,
) : SyncModule {
    private val changeStamps = HashMap<String, SyncDir.Entry>()
    private val ackStamps = HashMap<String, SyncDir.Entry>()
    private val acks = HashMap<String, List<TagAck>>()

    private val _remote = MutableStateFlow<Map<String, List<TagChange>>>(emptyMap())
    /** Die Listen der anderen Geräte, wie sie zuletzt lesbar waren. */
    val remote: StateFlow<Map<String, List<TagChange>>> = _remote.asStateFlow()

    override val enabled get() = isEnabled()
    override val usesSongs get() = true

    @OptIn(ExperimentalCoroutinesApi::class)
    override val changed: Flow<Long> = store.filterNotNull().flatMapLatest { it.edited }.map { WRITE_DELAY_MS }

    private lateinit var clock: SyncClock

    override fun attach(clock: SyncClock) {
        this.clock = clock
    }

    override fun deviceIdChanged(deviceId: String) {
        changeStamps.clear()
        ackStamps.clear()
        store.value?.deviceIdChanged(deviceId)
    }

    /** Ein anderer Ordner oder keiner mehr: Was bisher gelesen wurde, gilt dort nicht. Nie während [run]. */
    fun folderChanged() {
        changeStamps.clear()
        ackStamps.clear()
        acks.clear()
        _remote.value = emptyMap()
    }

    override fun run(folder: SyncFolder, context: SyncModule.Context, library: SyncModule.Library?): SyncModule.Result {
        val store = store.value ?: return SyncModule.Result()
        val state = library?.state ?: return SyncModule.Result()
        absorb(store)
        val errors = mutableListOf<UiText>()
        var clockAhead = false

        val changes = _remote.value.toMutableMap()
        for (file in SyncDocument.readOthers(folder, context.deviceId, context.identity, listOf(TagChangeList.CHANGES_NAME), TagChangeList.CHANGES_FORMAT, TagChangeList.VERSION, changeStamps)) {
            val parsed = file.document?.let { TagChangeList.changesFromMap(it.content, file.deviceId) }
            if (parsed == null || parsed.skipped > 0 || parsed.records.any { it.damaged.isNotEmpty() }) errors += file.error ?: UiText.Res(R.string.sync_device_file_damaged)
            if (parsed == null) continue
            // Eine Änderung aus der Zukunft stellt die Uhr nicht vor. Sie zählt trotzdem: Zeiten verschiedener Geräte werden nie verglichen.
            for (change in parsed.records) for (version in change.fields.values) for (time in version.stamp.times) if (!clock.observe(time)) clockAhead = true
            changes[file.deviceId] = parsed.records
        }
        _remote.value = changes

        for (file in SyncDocument.readOthers(folder, context.deviceId, context.identity, listOf(TagChangeList.ACKS_NAME), TagChangeList.ACKS_FORMAT, TagChangeList.VERSION, ackStamps)) {
            val parsed = file.document?.let { TagChangeList.acksFromMap(it.content) }
            if (parsed == null) errors += file.error ?: UiText.Res(R.string.sync_device_file_damaged) else acks[file.deviceId] = parsed.records
        }
        val participants = folder.otherDevices(context.deviceId).filter { TagChangeList.ACKS_NAME in folder.deviceFiles(it) }
        store.cleanUp(participants.associateWith { acks[it].orEmpty() })

        val own = store.ownChanges()
        val exists = TagChangeList.CHANGES_NAME in folder.deviceFiles(context.deviceId)
        if (own.isNotEmpty() || exists) {
            if (!write(folder, context, state, TagChangeList.CHANGES_NAME, TagChangeList.CHANGES_FORMAT, TagChangeList.changesToMap(own))) return SyncModule.Result(profileCopied = true)
            store.setWritten(own)
        }
        val ownAcks = (keptAcks(folder, context, changes.keys) + changes.flatMap { (deviceId, list) -> store.acks(deviceId, list) }).sortedWith(compareBy({ it.deviceId }, { it.id }))
        if (!write(folder, context, state, TagChangeList.ACKS_NAME, TagChangeList.ACKS_FORMAT, TagChangeList.acksToMap(ownAcks))) return SyncModule.Result(profileCopied = true)
        return SyncModule.Result(errors = errors.distinct(), clockAhead = clockAhead)
    }

    /** Quittungen für Geräte, deren Liste in dieser Sitzung noch nicht lesbar war: Fehlen heißt nicht, dass die Änderungen weg sind. */
    private fun keptAcks(folder: SyncFolder, context: SyncModule.Context, readable: Set<String>): List<TagAck> {
        val content = try {
            val data = folder.readDeviceFile(context.deviceId, TagChangeList.ACKS_NAME, context.identity) ?: return emptyList()
            SyncDocument.decode(data, context.deviceId, TagChangeList.ACKS_NAME, TagChangeList.ACKS_FORMAT, TagChangeList.VERSION).content
        } catch (e: SyncTooNewException) {
            throw e
        } catch (e: SyncException) {
            return emptyList()
        }
        return TagChangeList.acksFromMap(content)?.records.orEmpty().filter { it.deviceId !in readable && it.fields.isNotEmpty() }
    }

    /** false, wenn die App-Daten kopiert wurden. */
    private fun write(folder: SyncFolder, context: SyncModule.Context, state: SyncState, name: String, format: String, content: Map<String, Any?>): Boolean {
        val document = SyncDocument(name, format, state.reserveSeq(name, SyncDocument.contentHash(content)), content)
        return document.writeOwn(folder, context.deviceId, context.identity, context.app) != SyncDocument.WriteResult.COPIED
    }

    private companion object {
        const val WRITE_DELAY_MS = 10_000L
    }
}
