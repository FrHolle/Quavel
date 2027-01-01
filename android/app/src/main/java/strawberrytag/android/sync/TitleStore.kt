package strawberrytag.android.sync

import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.asStateFlow

/** Was die Oberfläche zu einem Titel zeigt, aus allen Geräten zusammen. */
data class SongStats(/** 0 bis 1, 0 = nicht bewertet. */ val rating: Double = 0.0, val plays: Long = 0, /** In Sekunden, 0 für nie. */ val lastPlayed: Long = 0)

/** Ablage von [TitleStore]; auf dem Gerät [SqliteTitleStorage], in den Tests im Speicher. */
interface TitleStorage {
    data class Own(val rating: TitleRating? = null, val plays: TitlePlays = TitlePlays())
    data class Remote(val deviceId: String, val record: TitleRecord)

    /** Nach [SyncSongs.Entry.id]. */
    fun loadOwn(): Map<Long, Own>
    fun saveOwn(id: Long, own: Own)
    fun loadRemote(): List<Remote>
    /** Ersetzt den Eintrag mit demselben Gerät und derselben Kennung. */
    fun saveRemote(remote: Remote)
}

/**
 * Bewertungen und Zähler dieses Geräts, auch ohne Sync, und dazu die Einträge der anderen Geräte. Die Werte der anderen gelten erst, wenn
 * das Abgleichen einmal bestätigt wurde ([confirm]). Darf aus jedem Thread verwendet werden und wartet nie auf den Sync-Ordner.
 */
class TitleStore(private val state: SyncState, private val storage: TitleStorage, private val songs: SyncSongs, private val clock: SyncClock) {

    /** Was sich mit [confirm] ändern würde. */
    data class Preview(val ratings: Boolean, val plays: Boolean, val ratingsIn: Int, val ratingsOut: Int, val playsIn: Int, val playsOut: Int)

    private class Matched(val ratings: MutableList<TitleRating> = ArrayList(2), val plays: MutableList<TitlePlays> = ArrayList(2))

    private val own = HashMap(storage.loadOwn())
    private val remote = HashMap<String, HashMap<String, TitleRecord>>()
    private val matched = HashMap<Long, Matched>()

    var ratingsJoined = state.value(RATINGS_JOINED) == "1"
        private set
    var playsJoined = state.value(PLAYS_JOINED) == "1"
        private set

    private val _stats = MutableStateFlow<Map<Long, SongStats>>(emptyMap())
    /** Nach ID im MediaStore, nur Titel mit Werten. */
    val stats: StateFlow<Map<Long, SongStats>> = _stats.asStateFlow()

    private val _edited = MutableSharedFlow<Unit>(extraBufferCapacity = 1)
    /** Hier wurde bewertet oder gezählt. */
    val edited: SharedFlow<Unit> = _edited.asSharedFlow()

    init {
        for (entry in storage.loadRemote()) remote.getOrPut(entry.deviceId) { HashMap() }[entry.record.uid] = entry.record
        // Nach einem Gerätewechsel sind die Daten da, die Geräte-ID ist neu.
        deviceIdChanged(clock.deviceId)
        val times = own.values.flatMap { listOfNotNull(it.rating?.time, it.plays.epoch) } +
            remote.values.flatMap { records -> records.values.flatMap { listOfNotNull(it.rating?.time, it.plays?.epoch) } }
        times.filter(::isUsable).maxOrNull()?.let(clock::restore)
        songsChanged()
    }

    /** Ein Gerät mit falscher Uhr soll nicht für immer gewinnen; es zählt, wenn seine Zeit gekommen ist. */
    private fun isUsable(time: SyncTimestamp) = time.ms <= clock.wallMs + SyncClock.MAX_DRIFT_MS

    /** [SyncSongs] hat andere Titel oder Schlüssel. */
    @Synchronized fun songsChanged() {
        matched.clear()
        for (records in remote.values) for (record in records.values) {
            val id = (songs.find(record.song) as? SongRefIndex.Found)?.id ?: continue
            val entry = matched.getOrPut(id) { Matched() }
            record.rating?.takeIf { isUsable(it.time) }?.let(entry.ratings::add)
            record.plays?.takeIf { it.epoch == null || isUsable(it.epoch) }?.let(entry.plays::add)
        }
        if (playsJoined) state.transaction { matched.keys.forEach(::adoptEpoch) }
        showAll()
    }

    /** Ein anderes Gerät hat zurückgesetzt: Was hier vorher gezählt wurde, zählt nicht mehr. */
    private fun adoptEpoch(id: Long) {
        val epoch = TitleStats.mergePlays(matched[id]?.plays ?: return).epoch ?: return
        val old = own[id] ?: TitleStorage.Own()
        val current = old.plays.epoch
        if (current == null || epoch > current) save(id, old.copy(plays = TitlePlays(epoch)))
    }

    private fun save(id: Long, value: TitleStorage.Own) {
        own[id] = value
        storage.saveOwn(id, value)
    }

    private fun rating(id: Long, joined: Boolean = ratingsJoined) =
        TitleStats.mergeRatings(listOfNotNull(own[id]?.rating) + if (joined) matched[id]?.ratings.orEmpty() else emptyList())?.value ?: 0.0

    private fun plays(id: Long, joined: Boolean = playsJoined) =
        TitleStats.mergePlays(listOfNotNull(own[id]?.plays) + if (joined) matched[id]?.plays.orEmpty() else emptyList())

    private fun statsOf(id: Long): SongStats? {
        val totals = plays(id)
        return SongStats(rating(id), totals.plays, totals.lastPlayed).takeIf { it != NONE }
    }

    private fun showAll() {
        _stats.value = buildMap {
            for (id in own.keys + matched.keys) {
                val entry = songs.entry(id)?.takeIf { it.isPresent } ?: continue
                statsOf(id)?.let { put(entry.collectionId, it) }
            }
        }
    }

    private fun edit(mediaIds: Collection<Long>, change: (TitleStorage.Own) -> TitleStorage.Own) {
        // Vor der Transaktion: SyncSongs ändert seine Titel in einer eigenen und hält dabei seine Sperre.
        val ids = mediaIds.mapNotNull { mediaId -> songs.idOf(mediaId)?.let { mediaId to it } }
        val changed = HashMap<Long, SongStats?>()
        state.transaction {
            for ((mediaId, id) in ids) {
                save(id, change(own[id] ?: TitleStorage.Own()))
                changed[mediaId] = statsOf(id)
            }
        }
        if (changed.isEmpty()) return
        _stats.value = _stats.value.toMutableMap().apply { for ((id, value) in changed) if (value == null) remove(id) else put(id, value) }
        _edited.tryEmit(Unit)
    }

    /** [value] 0 bis 1; 0 entfernt die Bewertung. */
    @Synchronized fun rate(mediaIds: Collection<Long>, value: Double) =
        edit(mediaIds) { it.copy(rating = TitleRating(value.takeIf { v -> v > 0 }?.coerceAtMost(1.0), clock.now())) }

    /** Der Titel lief bis zum Ende. */
    @Synchronized fun played(mediaId: Long, timeSec: Long) =
        edit(listOf(mediaId)) { it.copy(plays = it.plays.copy(count = it.plays.count + 1, lastPlayed = maxOf(it.plays.lastPlayed, timeSec))) }

    /** Der Titel lief lange genug für „Zuletzt gehört“. */
    @Synchronized fun listened(mediaId: Long, timeSec: Long) =
        edit(listOf(mediaId)) { it.copy(plays = it.plays.copy(lastPlayed = maxOf(it.plays.lastPlayed, timeSec))) }

    /** Die eigenen Einträge nach Kennung, für den Sync-Ordner. */
    @Synchronized fun ownRecords(): List<TitleRecord> = own.keys.sorted().mapNotNull { id ->
        val value = own.getValue(id)
        val entry = songs.entry(id) ?: return@mapNotNull null
        TitleRecord(entry.uid, entry.ref, value.rating, value.plays.takeIf { !it.isEmpty })
    }

    /** Einträge eines anderen Geräts; die, die dort fehlen, bleiben: Fehlen ist nie Löschen. */
    @Synchronized fun takeIn(deviceId: String, records: List<TitleRecord>) = state.transaction {
        val known = remote.getOrPut(deviceId) { HashMap() }
        for (record in records) {
            listOfNotNull(record.rating?.time, record.plays?.epoch).forEach(clock::observe)
            if (known[record.uid] == record) continue
            known[record.uid] = record
            storage.saveRemote(TitleStorage.Remote(deviceId, record))
        }
    }

    @Synchronized fun preview(ratings: Boolean, plays: Boolean): Preview? {
        val joinRatings = ratings && !ratingsJoined
        val joinPlays = plays && !playsJoined
        if (!joinRatings && !joinPlays) return null
        val present = (own.keys + matched.keys).filter { songs.entry(it)?.isPresent == true }
        return Preview(
            joinRatings, joinPlays,
            ratingsIn = if (joinRatings) present.count { !TitleStats.sameRating(rating(it, true), rating(it)) } else 0,
            ratingsOut = if (joinRatings) present.count { own[it]?.rating?.value != null } else 0,
            playsIn = if (joinPlays) present.count { plays(it, true).plays != plays(it).plays } else 0,
            playsOut = if (joinPlays) present.count { (own[it]?.plays?.count ?: 0) > 0 } else 0,
        )
    }

    /** Ab jetzt zählen die Werte der anderen Geräte mit, und die eigenen werden geschrieben. */
    @Synchronized fun confirm(preview: Preview) {
        state.transaction {
            if (preview.ratings) state.setValue(RATINGS_JOINED, "1")
            if (preview.plays) state.setValue(PLAYS_JOINED, "1")
        }
        ratingsJoined = ratingsJoined || preview.ratings
        playsJoined = playsJoined || preview.plays
        songsChanged()
        _edited.tryEmit(Unit)
    }

    /**
     * Was schon im Sync-Ordner steht, gehört dort weiter zur alten Geräte-ID; dieses Gerät zählt unter der neuen weiter.
     * Was nie abgeglichen wurde, bleibt das Eigene.
     */
    @Synchronized fun deviceIdChanged(deviceId: String) {
        val old = state.value(DEVICE)
        if (old == deviceId) return
        // Vor der Transaktion, siehe edit.
        val entries = own.keys.mapNotNull(songs::entry)
        state.transaction {
            if (old != null && (ratingsJoined || playsJoined)) {
                val records = remote.getOrPut(old) { HashMap() }
                for (entry in entries) {
                    val id = entry.id
                    val value = own.getValue(id)
                    val record = TitleRecord(entry.uid, entry.ref, value.rating.takeIf { ratingsJoined }, value.plays.takeIf { playsJoined && !it.isEmpty })
                    if (record.rating != null || record.plays != null) {
                        records[record.uid] = record
                        storage.saveRemote(TitleStorage.Remote(old, record))
                    }
                    save(id, TitleStorage.Own(value.rating.takeIf { !ratingsJoined }, if (playsJoined) TitlePlays(value.plays.epoch) else value.plays))
                }
                state.forgetSeqs()
            }
            state.setValue(DEVICE, deviceId)
        }
        songsChanged()
    }

    private companion object {
        const val DEVICE = "titles/device"
        const val RATINGS_JOINED = "titles/ratings_joined"
        const val PLAYS_JOINED = "titles/plays_joined"
        val NONE = SongStats()
    }
}
