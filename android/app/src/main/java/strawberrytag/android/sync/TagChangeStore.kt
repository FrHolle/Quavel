package strawberrytag.android.sync

import java.util.UUID
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.asStateFlow

/** Ablage von [TagChangeStore]; auf dem Gerät [SqliteTagChangeStorage], in den Tests im Speicher. */
interface TagChangeStorage {
    /** Was sonst noch zu einem Titel gehört. */
    data class SongInfo(
        /** Kennungen in den Änderungslisten. */
        val ids: List<String> = emptyList(),
        /** Schlüssel und Dateien aus den Änderungen, zusätzlich zu denen von [SyncSongs]. */
        val keys: List<String> = emptyList(),
        val files: List<String> = emptyList(),
        val cover: TagChange.Cover? = null,
        /** Geänderte Cover anderer Geräte, auf die nicht mehr hingewiesen wird. */
        val coverSeen: TagStamp = TagStamp(),
        /** Nach dem Zurücknehmen wieder offene Fassungen je Feld; ihr Gerät bietet sie vielleicht nicht mehr an. */
        val reopened: Map<String, List<TagVersion>> = emptyMap(),
    )

    /** Nach [SyncSongs.Entry.id], dann nach Feld. */
    fun loadFields(): Map<Long, Map<String, TagFieldState>>
    fun saveField(id: Long, field: String, state: TagFieldState)
    fun loadSongs(): Map<Long, SongInfo>
    fun saveSong(id: Long, info: SongInfo)
}

/** Die Tag-Änderungen dieses Geräts und der Stand jedes geänderten Felds. Darf aus jedem Thread verwendet werden. */
class TagChangeStore(private val state: SyncState, private val storage: TagChangeStorage, private val songs: SyncSongs, private val clock: SyncClock) {

    private val fields = HashMap<Long, HashMap<String, TagFieldState>>()
    private val infos = HashMap(storage.loadSongs())
    private val byId = HashMap<String, Long>()
    /** Die letzte eigene Änderung überhaupt und die letzte, die im Ordner steht. */
    private var last = state.value(LAST)?.let(SyncTimestamp::parse)
    private var written = state.value(WRITTEN)?.let(SyncTimestamp::parse)

    private val _edited = MutableSharedFlow<Unit>(extraBufferCapacity = 1)
    val edited: SharedFlow<Unit> = _edited.asSharedFlow()

    private val _waiting = MutableStateFlow(0)
    /** Titel mit Änderungen, die nicht mehr in die Datei passen. Sie folgen, sobald andere aufgeräumt sind. */
    val waiting: StateFlow<Int> = _waiting.asStateFlow()

    init {
        for ((id, states) in storage.loadFields()) fields[id] = HashMap(states)
        for ((id, info) in infos) info.ids.forEach { byId[it] = id }
        // Nach einem Gerätewechsel sind die Daten da, die Geräte-ID ist neu.
        deviceIdChanged(clock.deviceId)
        last?.let(clock::restore)
    }

    private val rules get() = TagChangeRules(clock.deviceId, last)

    /** Der Stand eines Felds; leer, wenn es nie geändert wurde. */
    @Synchronized fun fieldState(id: Long, field: String): TagFieldState = fields[id]?.get(field) ?: TagFieldState()

    private fun save(id: Long, field: String, value: TagFieldState) {
        fields.getOrPut(id) { HashMap() }[field] = value
        storage.saveField(id, field, value)
        // Was jetzt entschieden ist, braucht nicht mehr aufgehoben zu werden.
        val info = infos[id] ?: return
        val versions = info.reopened[field] ?: return
        val open = versions.filter { rules.ack(value, it) == null }
        if (open.size != versions.size) save(id, info.copy(reopened = if (open.isEmpty()) info.reopened - field else info.reopened + (field to open)))
    }

    private fun save(id: Long, info: TagChangeStorage.SongInfo) {
        infos[id] = info
        info.ids.forEach { byId[it] = id }
        storage.saveSong(id, info)
    }

    private fun now(): SyncTimestamp = clock.now().also {
        last = it
        state.setValue(LAST, it.toString())
    }

    /**
     * Nimmt die festgehaltenen Änderungen auf. [read] liest für einen abgebrochenen Eintrag, was wirklich in der Datei steht, wie
     * [TagSyncFields.of], null, wenn es gerade nicht geht. Was noch keinem Titel gehört, bleibt für das nächste Mal.
     */
    @Synchronized fun absorb(journal: TagJournal, read: (collectionId: Long) -> Map<String, List<String>>?) {
        var changed = false
        for ((name, entry) in journal.entries()) {
            val id = songs.idOf(entry.collectionId)
            val current = if (entry.done) entry.after else if (id == null) null else read(entry.collectionId)
            if (id == null || current == null) {
                // Der Titel ist inzwischen wohl gelöscht.
                if (journal.ageMs(name, clock.wallMs) > KEEP_JOURNAL_MS) journal.remove(name)
                continue
            }
            val changes = TagSyncFields.changes(entry.before, entry.after, entry.touched).filter { (field, values) -> current[field] == values.second }
            // Ob das Cover bei einem abgebrochenen Eintrag geschrieben wurde, zeigen die Tags nur, wenn sich auch welche geändert haben.
            val cover = entry.cover.takeIf { entry.done || changes.isNotEmpty() }
            if (changes.isNotEmpty() || cover != null) {
                state.transaction { record(id, entry, changes, cover) }
                changed = true
            }
            journal.remove(name)
        }
        if (changed) _edited.tryEmit(Unit)
    }

    private fun record(id: Long, entry: TagJournal.Entry, changes: Map<String, Pair<List<String>?, List<String>>>, cover: String?) {
        for ((field, values) in changes) {
            val (before, after) = values
            val old = fieldState(id, field)
            val new = if (TagFieldValue.isValid(field, after)) {
                rules.edited(old, before?.takeIf { TagFieldValue.isValid(field, it) }, after, now())
            } else {
                // Lässt sich nicht übertragen. Der bisherige Wert gilt hier nicht mehr und wird auch nicht weiter angeboten.
                old.copy(own = false)
            }
            if (new != old) save(id, field, new)
        }
        val info = infos[id] ?: TagChangeStorage.SongInfo()
        save(
            id,
            info.copy(
                ids = info.ids.ifEmpty { listOf(UUID.randomUUID().toString().replace("-", "")) },
                keys = (entry.keys + info.keys).distinct().take(SongRef.MAX_KEYS),
                files = (entry.files + info.files).distinct().take(SongRef.MAX_FILES),
                cover = if (cover != null) TagChange.Cover(cover == "removed", now()) else info.cover,
            ),
        )
    }

    /** Der Titel, der unter einer der Kennungen bekannt ist. */
    @Synchronized fun idFor(change: TagChange): Long? = change.ids.firstNotNullOfOrNull(byId::get)

    /** Ob zu der Änderung noch etwas zu entscheiden ist. */
    @Synchronized fun isOpen(change: TagChange): Boolean {
        val id = idFor(change) ?: return true
        if (change.cover != null && !isCoverSeen(id, change.cover)) return true
        val rules = rules
        return change.fields.any { (field, version) -> rules.ack(fieldState(id, field), version) == null }
    }

    @Synchronized fun isCoverSeen(id: Long, cover: TagChange.Cover) = infos[id]?.coverSeen?.contains(TagStamp(cover.time)) == true

    /** Nach dem Zurücknehmen wieder offene Fassungen, nach Titel und Feld. */
    @Synchronized fun reopened(): Map<Long, Map<String, List<TagVersion>>> = infos.filterValues { it.reopened.isNotEmpty() }.mapValues { it.value.reopened }

    @Synchronized fun decide(id: Long, field: String, here: List<String>, versions: List<TagVersion>) = rules.decide(fieldState(id, field), here, versions)

    /** Der Titel heißt ab jetzt auch so. Erst aufrufen, wenn für ihn etwas entschieden ist. */
    private fun addNames(id: Long, changes: List<TagChange>) {
        val info = infos[id] ?: TagChangeStorage.SongInfo()
        // Eine Kennung gehört nur zu einem Titel.
        val ids = (info.ids + changes.flatMap { it.ids }.filter { it !in byId }).distinct().take(TagChange.MAX_IDS)
        if (ids != info.ids) save(id, info.copy(ids = ids))
    }

    private fun decided(id: Long, changes: List<TagChange>, block: () -> Unit) {
        state.transaction {
            addNames(id, changes)
            block()
        }
        _edited.tryEmit(Unit)
    }

    /** Die Datei hat den Wert schon. */
    @Synchronized fun merged(id: Long, changes: List<TagChange>, field: String, here: List<String>, decision: TagDecision) =
        decided(id, changes) { save(id, field, rules.applied(fieldState(id, field), here, decision)) }

    /** Zum Zurücknehmen einer Übernahme. */
    data class Undo(val before: TagFieldState, val after: TagFieldState, val versions: List<TagVersion>)

    /**
     * [value] steht jetzt in der Datei, vorher stand dort [here]. Ein Konflikt oder ein anderer Wert als der vorgeschlagene ist eine
     * Entscheidung für alle Geräte.
     */
    @Synchronized fun taken(id: Long, changes: List<TagChange>, field: String, here: List<String>, value: List<String>, decision: TagDecision): Undo {
        val before = fieldState(id, field)
        decided(id, changes) {
            val everywhere = decision.result != TagDecision.Result.SUCCESSOR || value != decision.value
            save(id, field, if (everywhere) rules.edited(before, here, value, now(), decision.versions) else rules.applied(before, here, decision))
        }
        return Undo(before, fieldState(id, field), decision.versions)
    }

    /** Diese Fassungen sind auf diesem Gerät nicht gewünscht; die anderen erfahren den Wert von hier nicht. */
    @Synchronized fun declined(id: Long, changes: List<TagChange>, field: String, versions: List<TagVersion>) =
        decided(id, changes) { save(id, field, rules.declined(fieldState(id, field), versions)) }

    /** [value] steht nach dem Zurücknehmen wieder in der Datei. */
    @Synchronized fun undone(id: Long, field: String, value: List<String>, undo: Undo) {
        // Inzwischen ist mit dem Feld etwas anderes passiert.
        if (fieldState(id, field).stamp != undo.after.stamp) return
        decided(id, emptyList()) {
            val ownChange = undo.before.stamp.time(clock.deviceId) != undo.after.stamp.time(clock.deviceId)
            if (ownChange) {
                save(id, field, rules.edited(undo.after, undo.after.known, value, now()))
            } else {
                save(id, field, undo.before)
                val info = infos[id] ?: TagChangeStorage.SongInfo()
                save(id, info.copy(reopened = info.reopened + (field to (info.reopened[field].orEmpty() + undo.versions).distinct())))
            }
        }
    }

    /** Der Nutzer hat gesehen, dass das Cover geändert wurde. */
    @Synchronized fun coverSeen(id: Long, changes: List<TagChange>) = decided(id, changes) {
        val info = infos[id] ?: TagChangeStorage.SongInfo()
        save(id, info.copy(coverSeen = changes.mapNotNull { it.cover }.fold(info.coverSeen) { stamp, cover -> stamp + cover.time }))
    }

    /** Was dieses Gerät anbietet, höchstens so viel, wie in eine Datei passt. Die ältesten Änderungen gehen vor. */
    @Synchronized fun ownChanges(maxBytes: Int = MAX_BYTES): List<TagChange> {
        val rules = rules
        val all = infos.mapNotNull { (id, info) ->
            val own = fields[id].orEmpty().filterValues { it.own }.mapValues { rules.ownVersion(it.value) }
            val ref = songs.entry(id)?.ref
            if (ref == null || info.ids.isEmpty() || own.isEmpty() && info.cover == null) return@mapNotNull null
            val time = (own.values.mapNotNull { it.stamp.time(clock.deviceId) } + listOfNotNull(info.cover?.time)).min()
            time to TagChange(info.ids, ref.withEarlier(info.keys, info.files), own, cover = info.cover)
        }.sortedBy { it.first }
        var bytes = 0L
        val fitting = all.takeWhile { (_, change) ->
            bytes += SyncJson.write(TagChangeList.changesToMap(listOf(change))).toByteArray(Charsets.UTF_8).size
            bytes <= maxBytes
        }.take(TagChangeList.MAX_RECORDS)
        _waiting.value = all.size - fitting.size
        return fitting.map { it.second }.sortedBy { it.ids.first() }
    }

    /** [changes] stehen im Ordner. */
    @Synchronized fun setWritten(changes: List<TagChange>) {
        val newest = changes.flatMap { change -> change.fields.values.mapNotNull { it.stamp.time(clock.deviceId) } + listOfNotNull(change.cover?.time) }.maxOrNull() ?: return
        if (written.let { it == null || newest > it }) {
            written = newest
            state.setValue(WRITTEN, newest.toString())
        }
    }

    /** Was dieses Gerät mit den Änderungen von [deviceId] gemacht hat. */
    @Synchronized fun acks(deviceId: String, changes: List<TagChange>): List<TagAck> {
        val rules = rules
        return changes.mapNotNull { change ->
            val id = change.ids.firstNotNullOfOrNull(byId::get) ?: return@mapNotNull null
            val acks = change.fields.mapNotNull { (field, version) -> rules.ack(fieldState(id, field), version)?.let { field to TagAck.Field(version.stamp, it) } }.toMap()
            if (acks.isEmpty()) null else TagAck(deviceId, change.ids.first(), acks)
        }
    }

    /**
     * Zieht eigene Fassungen zurück, die alle beteiligten Geräte quittiert haben, und solche, die wenigstens eines quittiert hat, nach
     * 90 Tagen. [acks] enthält jedes beteiligte Gerät, auch ohne lesbare Quittungen.
     */
    @Synchronized fun cleanUp(acks: Map<String, List<TagAck>>) = state.transaction {
        // Je Kennung und Feld die Stände, die ein Gerät quittiert hat.
        val acked = acks.values.map { list ->
            HashMap<Pair<String, String>, TagStamp>().apply {
                for (ack in list) if (ack.deviceId == clock.deviceId) for ((field, value) in ack.fields) put(ack.id to field, value.stamp)
            }
        }
        for ((id, info) in infos.toMap()) {
            for ((field, value) in fields[id].orEmpty().toMap()) {
                if (!value.own) continue
                val count = acked.count { device -> info.ids.any { device[it to field] == value.stamp } }
                val old = value.stamp.time(clock.deviceId)?.let { clock.wallMs - it.ms > KEEP_MS } == true
                if (count > 0 && (count == acked.size || old)) save(id, field, value.copy(own = false))
            }
            if (info.cover != null && clock.wallMs - info.cover.time.ms > KEEP_COVER_MS) save(id, info.copy(cover = null))
        }
    }

    /**
     * Neue Geräte-ID, weil die App-Daten kopiert wurden. Was schon im Ordner steht, bietet dort das alte Gerät weiter an; nur der Rest
     * wird zur Änderung des neuen.
     */
    @Synchronized fun deviceIdChanged(deviceId: String) {
        val old = state.value(DEVICE)
        if (old == deviceId) return
        state.transaction {
            val oldWritten = written
            if (old != null) {
                fun isWritten(time: SyncTimestamp?) = time == null || oldWritten != null && time <= oldWritten
                last = null
                written = null
                state.setValue(LAST, "")
                state.setValue(WRITTEN, "")
                for ((id, states) in fields.toMap()) for ((field, value) in states.toMap()) {
                    if (!value.own) continue
                    save(id, field, if (isWritten(value.stamp.time(old))) value.copy(own = false) else value.copy(stamp = value.stamp + now()))
                }
                for ((id, info) in infos.toMap()) {
                    val cover = info.cover ?: continue
                    save(id, info.copy(cover = if (isWritten(cover.time)) null else cover.copy(time = now())))
                }
            }
            state.setValue(DEVICE, deviceId)
        }
    }

    private companion object {
        const val LAST = "tags_last"
        const val WRITTEN = "tags_written"
        const val DEVICE = "tags_device"
        const val DAY_MS = 24L * 60 * 60 * 1000
        const val KEEP_MS = 90 * DAY_MS
        const val KEEP_COVER_MS = 30 * DAY_MS
        const val KEEP_JOURNAL_MS = 30 * DAY_MS
        /** Unter den 8 MiB einer Datei bleibt Platz für Kopf und Verschlüsselung. */
        const val MAX_BYTES = 7 * 1024 * 1024
    }
}
