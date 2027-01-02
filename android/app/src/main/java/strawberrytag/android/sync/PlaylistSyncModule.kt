package strawberrytag.android.sync

import java.util.UUID
import java.util.concurrent.ConcurrentHashMap
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.drop
import kotlinx.coroutines.flow.filter
import kotlinx.coroutines.flow.map
import strawberrytag.android.UiText
import strawberrytag.android.data.LocalPlaylist
import strawberrytag.android.data.PlaylistEntry
import strawberrytag.android.data.PlaylistMatcher
import strawberrytag.android.data.Song

/** Die Playlists dieses Geräts, wie der Sync sie braucht. */
interface PlaylistAccess {
    val lists: StateFlow<List<LocalPlaylist>>

    /** Der jetzige Stand, aus der Datei gelesen; alle Einträge haben eine eigene [PlaylistEntry.uid]. */
    fun snapshot(): List<LocalPlaylist>

    /** Ersetzt [old] aus [snapshot]; false, wenn inzwischen etwas geändert wurde. */
    fun replace(old: List<LocalPlaylist>, new: List<LocalPlaylist>): Boolean

    /** Wartet, bis alles gespeichert ist; false, wenn das nicht geht. */
    fun flush(): Boolean

    /** Die Datei fehlte beim Start oder war unlesbar: Leere Playlists heißen dann nicht, dass etwas entfernt wurde. */
    val lost: Boolean
}

/**
 * Playlists: `playlists-0` bis `playlists-f` im Sync-Ordner. Nach dem Einschalten wird erst nur gelesen, bis [confirm] aufgerufen wird.
 * Änderungen findet der Vergleich mit den Einträgen, die zuletzt darin standen; die eigenen werden immer vor denen der anderen übernommen.
 */
class PlaylistSyncModule(
    private val playlists: PlaylistAccess,
    /** Die eingelesene Bibliothek. */
    private val librarySongs: () -> List<Song>,
    private val storage: (SyncState) -> PlaylistStorage,
    private val isEnabled: () -> Boolean,
) : SyncModule {

    /** Was sich mit [confirm] ändern würde. */
    data class Preview(/** Neu auf diesem Gerät. */ val listsIn: Int, /** Von hier für die anderen. */ val listsOut: Int, /** Titel der neuen, die hier fehlen. */ val missing: Int)

    /** Sammelt alles bis zu einem gemeinsamen Schreiben: Während einer Transaktion darf [SyncSongs] nicht gefragt werden. */
    private class Buffered(private val state: SyncState, private val storage: PlaylistStorage) : PlaylistStorage by storage {
        private val pending = ArrayList<() -> Unit>()
        override fun saveRow(row: PlaylistStorage.Row) { pending += { storage.saveRow(row) } }
        override fun removeRow(device: String, list: String, item: String) { pending += { storage.removeRow(device, list, item) } }
        override fun saveLocal(list: String, local: PlaylistStorage.Local) { pending += { storage.saveLocal(list, local) } }
        override fun removeLocal(list: String) { pending += { storage.removeLocal(list) } }
        fun setValue(key: String, value: String) { pending += { state.setValue(key, value) } }
        fun commit() {
            if (pending.isEmpty()) return
            state.transaction { pending.forEach { it() } }
            pending.clear()
        }
    }

    /** Erst mit der eingelesenen Bibliothek. */
    private class Loaded(val state: SyncState, val storage: Buffered, val lists: SyncPlaylists, val songs: SyncSongs, var joined: Boolean)

    private lateinit var clock: SyncClock
    private var loaded: Loaded? = null
    private val stamps = HashMap<String, SyncDir.Entry>()
    /** Eigene Dateien, die so im Ordner liegen: Hash des Inhalts und Stand der Datei. */
    private val checked = HashMap<String, Pair<String, SyncDir.Entry>>()
    private var cleanedMs = 0L
    private var lostHandled = false
    @Volatile private var confirmed = false
    /** Was die Oberfläche beim Löschen gefragt hat: nur hier (false) oder auf allen Geräten. */
    private val deletions = ConcurrentHashMap<String, Boolean>()
    /** So vom Sync hinterlassen; löst keinen neuen Lauf aus. */
    @Volatile private var applied: List<LocalPlaylist>? = null

    private var matcherSongs: List<Song>? = null
    private var matcher = PlaylistMatcher(emptyList())
    private var songsById = emptyMap<Long, Song>()

    private val _preview = MutableStateFlow<Preview?>(null)
    /** Wartet auf die Bestätigung. */
    val preview: StateFlow<Preview?> = _preview.asStateFlow()

    private val _removed = MutableStateFlow<List<SyncPlaylists.Removed>>(emptyList())
    /** Lassen sich mit [restore] zurückholen. */
    val removed: StateFlow<List<SyncPlaylists.Removed>> = _removed.asStateFlow()

    private val _synced = MutableStateFlow<Set<String>>(emptySet())
    /** Die Playlists dieses Geräts, die abgeglichen werden. */
    val synced: StateFlow<Set<String>> = _synced.asStateFlow()

    override val enabled get() = isEnabled()
    override val usesSongs get() = true
    override val changed: Flow<Long> = playlists.lists.drop(1).filter { it !== applied }.map { WRITE_DELAY_MS }

    override fun attach(clock: SyncClock) {
        this.clock = clock
    }

    override fun deviceIdChanged(deviceId: String) {
        stamps.clear()
        checked.clear()
        loaded?.let { takeDeviceId(it) }
    }

    private fun takeDeviceId(loaded: Loaded) {
        val old = loaded.state.value(DEVICE)
        if (old == clock.deviceId) return
        if (old != null) loaded.lists.changeDevice(old, loaded.state.value(WRITTEN)?.let(SyncTimestamp::parse))
        loaded.storage.setValue(DEVICE, clock.deviceId)
        loaded.storage.commit()
    }

    fun optionsChanged() {
        _preview.value = null
        confirmed = false
        if (!isEnabled()) turnedOff()
    }

    /** Die Oberfläche fragt dann nicht mehr nach anderen Geräten. */
    fun turnedOff() {
        _preview.value = null
        _removed.value = emptyList()
        _synced.value = emptySet()
    }

    /** Gilt ab dem nächsten Lauf. */
    fun confirm() {
        if (_preview.value == null) return
        _preview.value = null
        confirmed = true
    }

    /** Vor dem Löschen einer Playlist aus [synced]. */
    fun deleting(playlist: String, everywhere: Boolean) {
        deletions[playlist] = everywhere
    }

    /** Gilt ab dem nächsten Lauf. */
    fun restore(list: String) {
        val loaded = loaded ?: return
        loaded.lists.restore(list)
        loaded.storage.commit()
    }

    private fun load(library: SyncModule.Library): Loaded = loaded ?: run {
        val buffered = Buffered(library.state, storage(library.state))
        val lists = SyncPlaylists(clock, buffered, { (library.songs.find(it) as? SongRefIndex.Found)?.id })
        lists.latestTimestamp?.let(clock::restore)
        Loaded(library.state, buffered, lists, library.songs, library.state.value(JOINED) == "1").also {
            takeDeviceId(it)
            loaded = it
        }
    }

    override fun run(folder: SyncFolder, context: SyncModule.Context, library: SyncModule.Library?): SyncModule.Result {
        val loaded = load(library ?: return SyncModule.Result())
        val lists = loaded.lists
        readLibrary()

        if (playlists.lost && !lostHandled) {
            playlists.snapshot()
            // Alles wieder anlegen.
            for ((list, local) in lists.locals()) if (!local.hidden) {
                lists.setLocal(list, local.copy(playlist = if (list == SyncPlaylists.FAVORITES) local.playlist else "", shown = emptyList()))
                lists.saveLocal(list)
            }
            loaded.storage.commit()
        }
        lostHandled = true

        // Die eigenen Änderungen zuerst: Was ein anderes Gerät gerade gelöscht hat, soll hier nicht wie eine neue Änderung aussehen.
        if (loaded.joined) take(loaded, playlists.snapshot(), joining = false)

        val errors = mutableListOf<UiText>()
        var applied = 0
        for (file in SyncDocument.readOthers(folder, context.deviceId, context.identity, SyncPlaylists.fileNames, SyncPlaylists.FORMAT, SyncPlaylists.VERSION, stamps)) {
            file.error?.let { errors += it }
            val registers = SyncPlaylists.readFile(file.document?.content ?: continue, file.deviceId)
            lists.takeIn(file.deviceId, SyncPlaylists.fileNames.indexOf(file.name), registers)
            applied += registers.size
        }

        if (!loaded.joined) {
            if (!confirmed) {
                _preview.value = preview(loaded, playlists.snapshot())
                loaded.storage.commit()
                return SyncModule.Result(applied, errors.distinct())
            }
            take(loaded, playlists.snapshot(), joining = true)
            loaded.storage.setValue(JOINED, "1")
            loaded.joined = true
            confirmed = false
        }

        clean(loaded, errors.isEmpty())
        project(loaded)
        // Erst jetzt ist sicher, dass alles in den Playlists steht.
        if (playlists.flush()) lists.locals().keys.forEach(lists::saveLocal)
        lists.updateSongs { song -> (loaded.songs.find(song) as? SongRefIndex.Found)?.let { loaded.songs.entry(it.id) }?.ref }
        loaded.storage.commit()
        _removed.value = lists.removed()
        _synced.value = lists.locals().values.filter { !it.hidden && it.playlist.isNotEmpty() }.mapTo(HashSet()) { it.playlist }
        return SyncModule.Result(applied, errors.distinct(), profileCopied = !write(folder, context, loaded))
    }

    private fun readLibrary() {
        val songs = librarySongs()
        if (songs === matcherSongs) return
        matcherSongs = songs
        matcher = PlaylistMatcher(songs)
        songsById = songs.associateBy { it.id }
    }

    private fun clean(loaded: Loaded, allRead: Boolean) {
        val now = clock.wallMs
        if (now - cleanedMs > SyncPlaylists.DAY_MS) {
            val lastRun = loaded.state.value(LAST_RUN)?.toLongOrNull() ?: 0
            // Was nicht lesbar ist, gilt nicht als gelöscht.
            loaded.lists.clean(stale = allRead && lastRun > 0 && now - lastRun > SyncPlaylists.KEEP_DELETIONS_MS)
            cleanedMs = now
        }
        loaded.storage.setValue(LAST_RUN, now.toString())
    }

    private fun songRef(entry: PlaylistEntry, songs: SyncSongs): SongRef? = matcher.find(entry)?.let { songs.idOf(it.id) }?.let(songs::entry)?.ref

    private fun entries(list: LocalPlaylist, songs: SyncSongs) = list.entries.map { SyncPlaylists.Entry(it.uid, songRef(it, songs)) }

    /** Übernimmt, was an den Playlists dieses Geräts geändert wurde. */
    private fun take(loaded: Loaded, snapshot: List<LocalPlaylist>, joining: Boolean) {
        val lists = loaded.lists
        val present = snapshot.mapTo(HashSet()) { it.id }
        for ((list, local) in lists.locals()) {
            if (local.playlist.isEmpty() || local.playlist in present) continue
            if (deletions.remove(local.playlist) == true) lists.delete(list)
            else lists.setLocal(list, local.copy(playlist = "", hidden = true))
        }
        for (playlist in snapshot) {
            val entries = entries(playlist, loaded.songs)
            val list = lists.listOf(playlist.id) ?: listFor(lists, playlist, entries, joining) ?: continue
            lists.takeLocal(list, playlist.name, entries, joining = joining)
        }
    }

    /** Eine Liste für eine Playlist, die noch keine hat; null, wenn sie eine vorhandene Liste mit denselben Titeln wird. */
    private fun listFor(lists: SyncPlaylists, playlist: LocalPlaylist, entries: List<SyncPlaylists.Entry>, joining: Boolean): String? {
        val local = PlaylistStorage.Local(playlist.id, playlist.name)
        if (playlist.isFavorites) return SyncPlaylists.FAVORITES.also { lists.setLocal(it, local) }
        fun isFree(list: String) = lists.local(list)?.playlist.isNullOrEmpty()
        if (joining) {
            // Dieselbe Playlist, aus der Zeit, bevor die Sync-Daten hier verloren gingen.
            lists.findByItems(entries.map { it.id })?.takeIf { it != SyncPlaylists.FAVORITES && isFree(it) }?.let { list ->
                lists.setLocal(list, local)
                return list
            }
            lists.findTwin(playlist.name, entries.map { it.song })?.takeIf(::isFree)?.let { list ->
                // Sie bekommt deren Einträge in [project]; die jetzigen sind bis dahin keine neuen.
                lists.setLocal(list, local.copy(shown = entries.map { it.id }))
                return null
            }
        }
        return UUID.randomUUID().toString().also { lists.setLocal(it, local) }
    }

    /** Bringt die Playlists auf den Stand aller Geräte zusammen. */
    private fun project(loaded: Loaded) {
        val lists = loaded.lists
        while (true) {
            val snapshot = playlists.snapshot()
            take(loaded, snapshot, joining = false)
            for ((list, local) in lists.locals()) {
                if (local.playlist.isEmpty() || local.hidden) continue
                val twin = lists.findTwin(list) ?: continue
                if (lists.local(twin)?.playlist.isNullOrEmpty()) lists.replace(list, twin)
            }
            val new = snapshot.toMutableList()
            val locals = HashMap<String, PlaylistStorage.Local>()
            val gone = ArrayList<String>()
            for (list in (lists.locals().keys + lists.lists).sortedBy(lists::isAlive)) project(loaded, list, new, locals, gone)
            // Auch Gleiches vergleichen: Inzwischen kann jemand etwas geändert haben.
            val result = if (new == snapshot) snapshot else new.toList()
            applied = result
            if (!playlists.replace(snapshot, result)) continue
            gone.forEach(lists::removeLocal)
            locals.forEach(lists::setLocal)
            return
        }
    }

    private fun project(loaded: Loaded, list: String, playlists: MutableList<LocalPlaylist>, locals: HashMap<String, PlaylistStorage.Local>, gone: MutableList<String>) {
        val lists = loaded.lists
        var local = locals[list] ?: lists.local(list) ?: PlaylistStorage.Local()
        val favorites = list == SyncPlaylists.FAVORITES
        if (!lists.isAlive(list) && !(favorites && local.playlist.isNotEmpty())) {
            if (lists.local(list) == null) return
            gone += list
            if (local.playlist.isEmpty() || local.hidden) return
            val into = lists.replacedBy(list)
            if (into != null && lists.isAlive(into) && lists.local(into)?.let { it.playlist.isNotEmpty() || it.hidden } != true) {
                // Die Playlist bleibt und bekommt die Einträge der anderen Liste, es sind dieselben Titel.
                locals[into] = local
            } else {
                playlists.removeAll { it.id == local.playlist }
            }
            return
        }
        if (local.hidden) return

        if (local.playlist.isEmpty()) {
            local = local.copy(playlist = if (favorites) LocalPlaylist.FAVORITES else UUID.randomUUID().toString())
            if (playlists.none { it.id == local.playlist }) playlists += LocalPlaylist(local.playlist, lists.name(list))
        }
        val at = playlists.indexOfFirst { it.id == local.playlist }.takeIf { it >= 0 } ?: return
        val old = playlists[at]
        val target = lists.target(list)
        val targetIds = target.mapTo(HashSet()) { it.id }
        val oldEntries = old.entries.associateBy { it.uid }
        val notSynced = HashSet<String>()
        for (entry in old.entries) if (entry.uid !in targetIds && songRef(entry, loaded.songs) == null) notSynced += entry.uid
        val entries = target.associate { item ->
            val known = oldEntries[item.id]
            // Ohne Pfad stand der Titel bisher ausgegraut da.
            val song = if (known != null && known.path.isNotEmpty() && matcher.find(known) != null) null else item.songId?.let(loaded.songs::entry)?.let { songsById[it.collectionId] }
            item.id to when {
                song != null -> PlaylistEntry(song).copy(uid = item.id)
                known != null -> known
                // Steht ausgegraut in der Liste, bis der Titel auf das Gerät kommt.
                else -> PlaylistEntry(0, "", item.song.title, item.song.artist, item.song.lengthMs, item.id)
            }
        }
        val arranged = SyncPlaylists.arrange(old.entries.map { it.uid }, notSynced, target.map { it.id })
        val name = if (favorites) old.name else lists.name(list)
        playlists[at] = old.copy(name = name, entries = arranged.map { entries[it] ?: oldEntries.getValue(it) })
        locals[list] = local.copy(name = name, shown = target.map { it.id })
    }

    private fun preview(loaded: Loaded, snapshot: List<LocalPlaylist>): Preview {
        val lists = loaded.lists
        val same = HashSet<String>()
        var out = 0
        for (playlist in snapshot) {
            val entries = entries(playlist, loaded.songs)
            if (playlist.isFavorites) {
                // Werden zusammengelegt, es gibt sie auf jedem Handy.
                same += SyncPlaylists.FAVORITES
                if (entries.any { it.song != null }) out++
                continue
            }
            val list = lists.findByItems(entries.map { it.id }) ?: lists.findTwin(playlist.name, entries.map { it.song })
            if (list == null || !same.add(list)) out++
        }
        val new = lists.lists.filter { lists.isAlive(it) && it !in same }
        return Preview(new.size, out, (new + SyncPlaylists.FAVORITES).sumOf { list -> lists.target(list).count { it.songId == null } })
    }

    /** false, wenn die App-Daten kopiert wurden. */
    private fun write(folder: SyncFolder, context: SyncModule.Context, loaded: Loaded): Boolean {
        val existing = folder.deviceFiles(context.deviceId)
        SyncPlaylists.fileNames.forEachIndexed { index, name ->
            val content = loaded.lists.ownFile(index)
            if (name !in existing && content.values.all { (it as List<*>).isEmpty() }) return@forEachIndexed
            val hash = SyncDocument.contentHash(content)
            val entry = existing[name]
            if (entry != null && checked[name] == hash to entry) return@forEachIndexed
            val document = SyncDocument(name, SyncPlaylists.FORMAT, loaded.state.reserveSeq(name, hash), content)
            when (document.writeOwn(folder, context.deviceId, context.identity, context.app)) {
                SyncDocument.WriteResult.COPIED -> return false
                SyncDocument.WriteResult.WRITTEN -> Unit
                SyncDocument.WriteResult.UNCHANGED -> if (entry != null && entry.size >= 0 && entry.modifiedMs > 0) checked[name] = hash to entry
            }
        }
        loaded.lists.latestOwnTimestamp?.let { loaded.storage.setValue(WRITTEN, it.toString()) }
        loaded.storage.commit()
        return true
    }

    private companion object {
        const val WRITE_DELAY_MS = 30_000L
        const val DEVICE = "playlists/device"
        const val JOINED = "playlists/joined"
        const val WRITTEN = "playlists/written"
        const val LAST_RUN = "playlists/last_run"
    }
}
