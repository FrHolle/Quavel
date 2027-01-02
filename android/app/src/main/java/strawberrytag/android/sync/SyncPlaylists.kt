package strawberrytag.android.sync

import kotlin.random.Random

/** Ablage von [SyncPlaylists]; auf dem Gerät [SqlitePlaylistStorage], in den Tests im Speicher. */
interface PlaylistStorage {
    data class Row(
        val device: String,
        val register: PlaylistRegister,
        /** Seit wann es nicht mehr in der Datei seines Geräts steht, 0, solange es dort ist. */
        val goneMs: Long = 0,
    )

    /** Was der Sync über die Playlist dieses Geräts weiß, die zu einer Liste gehört. */
    data class Local(
        /** Leer, wenn es keine gibt. */
        val playlist: String = "",
        val name: String = "",
        /** Nur hier entfernt. */
        val hidden: Boolean = false,
        /** Die Einträge, die sie zuletzt hatte. Was davon fehlt, wurde hier entfernt. */
        val shown: List<String> = emptyList(),
    )

    fun loadRows(): List<Row>
    fun loadLocals(): Map<String, Local>
    fun saveRow(row: Row)
    fun removeRow(device: String, list: String, item: String)
    fun saveLocal(list: String, local: Local)
    fun removeLocal(list: String)
}

/** Der Kopf einer Liste oder einer ihrer Einträge, mit der Zeit seiner letzten Änderung. */
data class PlaylistRegister(
    val list: String,
    /** Leer beim Kopf der Liste. */
    val item: String = "",
    val deleted: Boolean = false,
    val time: SyncTimestamp,
    /** Nur beim Kopf. */
    val name: String = "",
    /** Nur beim Kopf: aus einer Playlist, die es schon vor dem Abgleich gab. */
    val joined: Boolean = false,
    /** Nur beim Kopf: gelöscht, weil diese Liste dieselben Titel hat. */
    val into: String = "",
    /** Nur bei Einträgen, die nicht gelöscht sind, wie [song]. */
    val position: String = "",
    val song: SongRef? = null,
) {
    val isHead get() = item.isEmpty()
    val fileIndex get() = Character.digit((if (isHead) list else item)[0], 16)

    fun toMap(): Map<String, Any?> = LinkedHashMap<String, Any?>().apply {
        if (isHead) {
            put("id", list)
            put("name", name)
            if (joined) put("joined", true)
            if (into.isNotEmpty()) put("into", into)
        } else {
            put("list", list)
            put("id", item)
            if (!deleted) {
                put("pos", position)
                put("song", song!!.toMap())
            }
        }
        if (deleted) put("deleted", true)
        put("t", time.toString())
    }

    companion object {
        private val idPattern = Regex("^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$")

        /** Eine UUID in Kleinbuchstaben. */
        fun isValidId(id: String) = idPattern.matches(id)

        /** null, wenn es beschädigt ist. */
        fun fromMap(map: Map<*, *>, head: Boolean): PlaylistRegister? {
            val time = (map["t"] as? String)?.let(SyncTimestamp::parse)?.takeIf { it.ms > 0 } ?: return null
            val deleted = map["deleted"] == true
            val id = map["id"] as? String ?: return null
            if (!isValidId(id)) return null
            if (head) {
                val name = map["name"] as? String ?: ""
                val into = map["into"] as? String ?: ""
                if (name.length > SongRef.MAX_TEXT_LENGTH || (into.isNotEmpty() && !isValidId(into))) return null
                return PlaylistRegister(id, deleted = deleted, time = time, name = name, joined = map["joined"] == true, into = into)
            }
            val list = map["list"] as? String ?: return null
            if (list != SyncPlaylists.FAVORITES && !isValidId(list)) return null
            if (deleted) return PlaylistRegister(list, id, deleted = true, time = time)
            val position = (map["pos"] as? String)?.takeIf(PlaylistPositions::isValid)?.trimEnd('0')?.takeIf { it.isNotEmpty() } ?: return null
            val song = (map["song"] as? Map<*, *>)?.let(SongRef::fromMap) ?: return null
            return PlaylistRegister(list, id, time = time, position = position, song = song)
        }
    }
}

/** Die Stellen der Einträge: Brüche zur Basis 62, zwischen zwei passt immer noch eine. */
object PlaylistPositions {
    private const val DIGITS = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
    private const val DIGIT_COUNT = 8
    private const val RANGE = 218_340_105_584_896L // 62^8
    // Am Ende einer Liste geht es in kleinen Schritten weiter, so bleiben die Stellen kurz. Der zufällige Anfang verhindert, dass sich Titel
    // mischen, die zwei Geräte gleichzeitig anhängen.
    private const val STEP = 238_328L // 62^3
    private const val JUMP = 916_132_832L // 62^5
    private const val MAX_LENGTH = 200

    fun isValid(position: String) = position.length <= MAX_LENGTH && position.all { it in DIGITS }

    private fun value(position: String) = (0 until DIGIT_COUNT).fold(0L) { value, i -> value * 62 + (position.getOrNull(i)?.let(DIGITS::indexOf) ?: 0) }

    private fun text(value: Long): String {
        val text = CharArray(DIGIT_COUNT)
        var rest = value
        for (i in DIGIT_COUNT - 1 downTo 0) {
            text[i] = DIGITS[(rest % 62).toInt()]
            rest /= 62
        }
        return String(text)
    }

    /** [count] aufsteigende Stellen nach [after] und vor [before], leer für keine Grenze. [random] gibt eine Zahl von 0 bis unter der Grenze. */
    fun between(after: String, before: String, count: Int, random: (Long) -> Long): List<String> {
        if (count <= 0) return emptyList()
        var prefix = ""
        var low = after
        var high = before
        var openStart = after.isEmpty() && before.isNotEmpty()
        var openEnd = before.isEmpty()
        while (true) {
            val x = if (after.isEmpty() && before.isEmpty()) RANGE / 2 else value(low)
            val y = if (openEnd) RANGE else value(high)
            if (y - x - 1 >= count) {
                val limit = if (openStart || openEnd) minOf(y - x, JUMP + count * STEP) else y - x
                val step = (limit / (count * 16L)).coerceIn(1, STEP)
                val first = (if (openStart) y - limit else x) + 1 + random(limit - 1 - (count - 1) * step)
                return List(count) { prefix + text(first + it * step).trimEnd('0') }
            }
            // Mit diesen Ziffern ist kein Platz mehr: hinter der unteren Grenze weiter.
            prefix += text(x)
            low = low.drop(DIGIT_COUNT)
            if (x == y) {
                high = high.drop(DIGIT_COUNT)
            } else {
                high = ""
                openEnd = true
                openStart = false
            }
        }
    }
}

/**
 * Die Playlists aller Geräte und die Regeln, nach denen sie zusammenkommen (docs/sync-format-v1.md, „Playlists“). Der Kopf einer Liste und
 * jeder ihrer Einträge zählen für sich, jeweils mit der neuesten Zeit. Die Playlists dieses Geräts kennt die Klasse nicht: Sie erfährt mit
 * [takeLocal], was darin steht, und sagt mit [target], was darin stehen soll. Gleiche Regeln wie `src/sync/syncplaylists.cpp` am Desktop.
 */
class SyncPlaylists(
    private val clock: SyncClock,
    private val storage: PlaylistStorage?,
    /** Die Kennung eines Titels dieses Geräts, null, wenn er fehlt oder nicht eindeutig ist. */
    private val findSong: (SongRef) -> Long?,
    private val random: (Long) -> Long = { Random.nextLong(it) },
) {
    private data class Key(val list: String, val item: String)

    private class Items(var head: PlaylistRegister? = null, val items: HashMap<String, PlaylistRegister> = HashMap(), var lastChange: SyncTimestamp? = null)

    class Entry(val id: String, /** null, wenn er nicht abgeglichen wird. */ val song: SongRef?)
    class TargetItem(val id: String, val song: SongRef, /** null, wenn er hier fehlt. */ val songId: Long?)

    /** Hier nicht zu sehen, aber zurückzuholen: nur hier entfernt, oder in den letzten 30 Tagen auf allen Geräten gelöscht. */
    data class Removed(val list: String, val name: String, val deleted: Boolean, val count: Int, /** Nur bei [deleted]. */ val timeMs: Long)

    /** Nach Gerät, auch die eigenen. */
    private val rows = HashMap<String, HashMap<Key, PlaylistStorage.Row>>()
    /** Was davon gilt. */
    private val merged = HashMap<String, Items>()
    private val locals = HashMap<String, PlaylistStorage.Local>()

    init {
        storage?.loadRows()?.forEach { rows.getOrPut(it.device) { HashMap() }[key(it.register)] = it }
        storage?.loadLocals()?.let(locals::putAll)
        rebuild()
    }

    private fun key(register: PlaylistRegister) = Key(register.list, register.item)

    private fun newer(a: SyncTimestamp, b: SyncTimestamp?) = b == null || a > b

    /** Ein Gerät mit falscher Uhr soll nicht für immer gewinnen; es zählt, wenn seine Zeit gekommen ist. */
    private fun isUsable(time: SyncTimestamp) = time.ms <= clock.wallMs + SyncClock.MAX_DRIFT_MS

    val latestTimestamp: SyncTimestamp? get() = merged.values.flatMap { listOfNotNull(it.head?.time, it.lastChange) }.maxOrNull()

    /** Der neueste eigene Zeitstempel. */
    val latestOwnTimestamp: SyncTimestamp? get() = rows[clock.deviceId]?.values?.maxOfOrNull { it.register.time }

    private fun merge(register: PlaylistRegister) {
        if (!isUsable(register.time)) return
        val list = merged.getOrPut(register.list) { Items() }
        if (register.isHead) {
            if (newer(register.time, list.head?.time)) list.head = register
            return
        }
        if (newer(register.time, list.items[register.item]?.time)) list.items[register.item] = register
        if (newer(register.time, list.lastChange)) list.lastChange = register.time
    }

    private fun rebuild() {
        merged.clear()
        for (device in rows.values) device.values.forEach { merge(it.register) }
    }

    private fun put(register: PlaylistRegister) {
        val row = PlaylistStorage.Row(clock.deviceId, register)
        rows.getOrPut(row.device) { HashMap() }[key(register)] = row
        storage?.saveRow(row)
        merge(register)
    }

    private fun removeRow(device: String, key: Key) {
        rows[device]?.remove(key)
        storage?.removeRow(device, key.list, key.item)
    }

    /** Übernimmt eine Datei eines anderen Geräts. */
    fun takeIn(device: String, fileIndex: Int, registers: List<PlaylistRegister>) {
        val known = rows.getOrPut(device) { HashMap() }
        val seen = HashSet<Key>()
        for (register in registers) {
            if (register.fileIndex != fileIndex) continue
            clock.observe(register.time)
            val key = key(register)
            seen += key
            val old = known[key]
            // Eine Datei könnte immer wieder neue Einträge bringen, die alten bleiben eine Weile.
            if (old == null && known.size >= MAX_DEVICE_ROWS) continue
            // Dieselbe Änderung, aber das Gerät kennt inzwischen mehr Namen des Titels.
            val renamed = old != null && register.time == old.register.time && register.song != old.register.song
            val newer = old == null || register.time > old.register.time || renamed
            if (old != null && old.goneMs == 0L && !newer) continue
            val row = PlaylistStorage.Row(device, if (newer) register else old!!.register)
            known[key] = row
            storage?.saveRow(row)
        }
        // Ein Gerät lässt weg, was ein anderes später geändert hat. Bis das auch hier ankommt, gilt der alte Stand.
        for ((key, old) in known.entries.toList()) {
            if (old.goneMs != 0L || old.register.fileIndex != fileIndex || key in seen) continue
            val row = old.copy(goneMs = clock.wallMs)
            known[key] = row
            storage?.saveRow(row)
        }
        rebuild()
    }

    /**
     * Ergänzt die Namen, die die Titel der eigenen Einträge inzwischen haben, damit auch Geräte sie finden, die nur die neuen Tags kennen. Der
     * Eintrag gilt damit nicht als geändert, seine Zeit bleibt. [current] gibt null, wenn der Titel hier fehlt.
     */
    fun updateSongs(current: (SongRef) -> SongRef?) {
        var changed = false
        for ((key, row) in rows[clock.deviceId].orEmpty().toMap()) {
            val old = row.register.song ?: continue
            // So, wie er geschrieben und wieder gelesen wird.
            val song = current(old)?.withEarlier(old.keys, old.files)?.let { SongRef.fromMap(it.toMap()) } ?: continue
            if (song == old) continue
            val new = row.copy(register = row.register.copy(song = song))
            rows.getValue(clock.deviceId)[key] = new
            storage?.saveRow(new)
            changed = true
        }
        if (changed) rebuild()
    }

    /** Was in eine Datei dieses Geräts gehört. */
    fun ownFile(fileIndex: Int): Map<String, Any?> {
        val own = rows[clock.deviceId].orEmpty().values.map { it.register }.filter { register ->
            // Nur, was noch gilt.
            val list = merged[register.list]
            register.fileIndex == fileIndex && (if (register.isHead) list?.head else list?.items?.get(register.item))?.time == register.time
        }.sortedWith(compareBy({ it.list }, { it.item }))
        return linkedMapOf("lists" to own.filter { it.isHead }.map { it.toMap() }, "items" to own.filterNot { it.isHead }.map { it.toMap() })
    }

    /**
     * Vergisst, was zu alt ist. [stale], wenn dieses Gerät so lange nicht abgeglichen hat, dass im Ordner Löschungen fehlen können.
     */
    fun clean(stale: Boolean) {
        val now = clock.wallMs
        // Die Geräte, die noch einen älteren Stand in ihren Dateien haben, brauchen die Löschung.
        val others = HashSet<Key>()
        for ((device, known) in rows) {
            if (device == clock.deviceId) continue
            val expired = known.filterValues { row ->
                // Eine Löschung bleibt länger als das, was sie gelöscht hat.
                row.goneMs != 0L && (stale || now - row.goneMs > KEEP_DELETIONS_MS + if (row.register.deleted) KEEP_REMOVED_MS else 0)
            }.keys.toList()
            expired.forEach { removeRow(device, it) }
            known.filterValues { it.goneMs == 0L }.keys.let(others::addAll)
        }
        val listsOfOthers = others.mapTo(HashSet()) { it.list }
        val own = rows[clock.deviceId].orEmpty().toMap()
        val listsWithItems = HashSet<String>()
        for ((key, row) in own) {
            val register = row.register
            val list = merged[key.list]
            val newest = if (register.isHead) list?.head?.time else list?.items?.get(key.item)?.time
            if (newest != null && newest.device != clock.deviceId) {
                removeRow(clock.deviceId, key)
                continue
            }
            if (register.isHead) continue
            val head = list?.head
            val oldList = !isAlive(key.list) && head != null && head.deleted && now - head.time.ms > KEEP_DELETIONS_MS
            val oldItem = register.deleted && now - register.time.ms > KEEP_DELETIONS_MS
            if ((oldList || oldItem) && key !in others) removeRow(clock.deviceId, key) else listsWithItems += key.list
        }
        for ((key, row) in own) {
            val register = row.register
            if (!register.isHead || !register.deleted || now - register.time.ms <= KEEP_DELETIONS_MS) continue
            if (!isAlive(key.list) && key.list !in listsOfOthers && key.list !in listsWithItems) removeRow(clock.deviceId, key)
        }
        rebuild()
    }

    /** Die Dateien der alten Geräte-ID bleiben im Ordner. Was nach [written] entstand, steht dort noch nicht und bekommt die neue. */
    fun changeDevice(old: String, written: SyncTimestamp?) {
        for ((key, row) in rows[old].orEmpty().toMap()) {
            if (!newer(row.register.time, written)) continue
            removeRow(old, key)
            // Die Reihenfolge der Änderungen bleibt, eine gelöschte Liste bleibt gelöscht.
            put(row.register.copy(time = row.register.time.copy(device = clock.deviceId)))
        }
        rebuild()
    }

    val lists: List<String> get() = merged.keys.sorted().take(MAX_LISTS)

    fun isAlive(list: String): Boolean {
        val items = merged[list] ?: return false
        if (list == FAVORITES) return items.items.values.any { !it.deleted }
        val head = items.head ?: return false
        return !head.deleted || items.lastChange?.let { it > head.time } == true
    }

    fun name(list: String) = merged[list]?.head?.name.orEmpty()

    /** Die Liste, durch die diese ersetzt wurde. */
    fun replacedBy(list: String): String? = if (isAlive(list)) null else merged[list]?.head?.into?.ifEmpty { null }

    /** Die Liste, zu der einer dieser Einträge gehört. */
    fun findByItems(items: Collection<String>): String? = merged.entries.firstOrNull { (_, list) -> items.any { it in list.items } }?.key

    private fun order(list: String): List<PlaylistRegister> =
        merged[list]?.items?.values.orEmpty().filter { !it.deleted }.sortedWith(compareBy({ it.position }, { it.item }))

    /** Gleich für denselben Titel, auch wenn er hier fehlt. */
    fun identity(song: SongRef): String = findSong(song)?.toString() ?: song.keys.first()

    /** Eine Liste mit diesem Namen und denselben Titeln in derselben Reihenfolge. */
    fun findTwin(name: String, songs: List<SongRef?>, except: String? = null): String? {
        val identities by lazy { songs.map { it?.let(::identity) } }
        return lists.firstOrNull { list ->
            if (list == except || list == FAVORITES || !isAlive(list) || name(list) != name) return@firstOrNull false
            val order = order(list)
            order.size == songs.size && order.indices.all { identity(order[it].song!!) == identities[it] }
        }
    }

    /** Dasselbe für eine Liste dieses Geräts von vor dem Abgleich, wenn von beiden sie es ist, die geht. */
    fun findTwin(list: String): String? {
        val head = merged[list]?.head ?: return null
        if (!head.joined || head.time.device != clock.deviceId || !isAlive(list)) return null
        val twin = findTwin(head.name, order(list).map { it.song }, list) ?: return null
        // Sind beide von vor dem Abgleich, entscheidet das andere Gerät genauso.
        return twin.takeIf { merged[twin]?.head?.joined != true || twin < list }
    }

    /** Alle Einträge in ihrer Reihenfolge. */
    fun target(list: String): List<TargetItem> {
        val identities = HashSet<String>()
        return order(list).asSequence().map { TargetItem(it.item, it.song!!, findSong(it.song)) }
            .filter { list != FAVORITES || identities.add(it.songId?.toString() ?: it.song.keys.first()) }
            .take(MAX_ITEMS).toList()
    }

    fun removed(): List<Removed> = lists.mapNotNull { id ->
        val list = merged.getValue(id)
        val alive = isAlive(id)
        val head = list.head
        if (alive) {
            if (locals[id]?.hidden != true) return@mapNotNull null
        } else if (head == null || head.into.isNotEmpty() || clock.wallMs - head.time.ms > KEEP_REMOVED_MS) {
            return@mapNotNull null
        }
        Removed(id, head?.name.orEmpty(), !alive, list.items.values.count { !it.deleted }, if (alive) 0 else head!!.time.ms)
    }.sortedWith(compareBy({ it.name }, { it.list }))

    fun locals(): Map<String, PlaylistStorage.Local> = locals.toMap()
    fun local(list: String): PlaylistStorage.Local? = locals[list]
    fun listOf(playlist: String): String? = locals.entries.firstOrNull { it.value.playlist == playlist }?.key

    /**
     * [setLocal] und [takeLocal] ändern nur hier; gespeichert wird mit [saveLocal], wenn die Playlist selbst gespeichert ist. Sonst sähe ein
     * Absturz dazwischen so aus, als wären ihre Einträge hier entfernt worden.
     */
    fun setLocal(list: String, local: PlaylistStorage.Local) {
        locals[list] = local
    }

    fun saveLocal(list: String) {
        locals[list]?.let { storage?.saveLocal(list, it) }
    }

    fun removeLocal(list: String) {
        if (locals.remove(list) != null) storage?.removeLocal(list)
    }

    /**
     * Hält fest, was an der Playlist geändert wurde. [unavailable] sind Einträge, die nur fehlen, weil ihre Datei fehlt. Gibt zurück, ob sich
     * etwas geändert hat.
     */
    fun takeLocal(list: String, name: String, entries: List<Entry>, unavailable: Set<String> = emptySet(), joining: Boolean = false): Boolean {
        val favorites = list == FAVORITES
        val before = locals[list] ?: PlaylistStorage.Local()
        // Alles von einem Mal hat dieselbe Zeit.
        var changed = false
        val time by lazy { changed = true; clock.now() }
        fun find(id: String) = merged[list]?.items?.get(id)
        fun isKnown(id: String) = find(id)?.deleted == false
        fun remove(id: String) = put(PlaylistRegister(list, id, deleted = true, time = time))

        // Was zwei Geräte in die Favoriten aufgenommen haben, ist nur einmal zu sehen und geht deshalb auch zusammen.
        val sameSongs = if (favorites) order(list).groupBy({ identity(it.song!!) }, { it.item }) else emptyMap()
        fun removeSame(register: PlaylistRegister) =
            sameSongs[identity(register.song!!)].orEmpty().filter { it != register.item && isKnown(it) }.forEach(::remove)

        if (!favorites && (merged[list]?.head == null || (!joining && name != before.name))) {
            put(PlaylistRegister(list, time = time, name = name.take(SongRef.MAX_TEXT_LENGTH), joined = joining))
        }

        val present = entries.mapTo(HashSet()) { it.id }
        for (id in before.shown) {
            if (id in present || id in unavailable) continue
            val register = find(id)?.takeIf { !it.deleted } ?: continue
            remove(id)
            if (favorites) removeSame(register)
        }

        val shown = HashMap<String, Int>().apply { for (id in before.shown) putIfAbsent(id, size) }
        val items = HashMap(merged[list]?.items.orEmpty())
        class Step(val entry: Entry, val known: Boolean, var anchor: Boolean = false)
        val steps = ArrayList<Step>()
        val indexes = ArrayList<Int>()
        val indexed = ArrayList<Step>()
        val taken = HashSet<String>()
        for (entry in entries) {
            if (entry.id in taken) continue
            val known = items[entry.id]?.deleted == false
            val index = shown[entry.id]
            if (!known) {
                if (entry.song == null) continue
                // Ein anderes Gerät hat ihn entfernt, er steht nur noch hier. Ohne den Stand von vorher ist nicht zu sehen, ob er neu dazukam.
                if (index != null || (entry.id in items && joining)) continue
            }
            taken += entry.id
            // Einer, der bisher nicht zu sehen war, bleibt an seiner Stelle.
            if (known && index == null) continue
            val step = Step(entry, known)
            steps += step
            if (known) {
                indexes += index!!
                indexed += step
            }
        }
        longestAscending(indexes).forEachIndexed { i, anchor -> indexed[i].anchor = anchor }

        if (steps.any { !it.anchor }) {
            val moving = steps.filter { !it.anchor }.mapTo(HashSet()) { it.entry.id }
            // Die Einträge, die bleiben, auch die hier fehlenden.
            val staying = order(list).filter { it.item !in moving }
            var positions = staying.map { it.position }
            if (positions.zipWithNext().any { it.first == it.second }) {
                // Zwei Geräte haben dieselbe Stelle benutzt, dazwischen passt nichts.
                positions = PlaylistPositions.between("", "", staying.size, random)
                staying.forEachIndexed { i, register -> put(register.copy(position = positions[i], time = time)) }
            }
            val orderIndex = staying.withIndex().associate { it.value.item to it.index }
            var tooLong = false
            var lastAnchor = -1
            var start = 0
            while (start < steps.size) {
                if (steps[start].anchor) {
                    lastAnchor = orderIndex.getValue(steps[start].entry.id)
                    start++
                    continue
                }
                var end = start
                while (end < steps.size && !steps[end].anchor) end++
                val after = if (end == steps.size) positions.lastOrNull().orEmpty() else if (lastAnchor == -1) "" else positions[lastAnchor]
                val before2 = if (end == steps.size) "" else positions.getOrNull(lastAnchor + 1).orEmpty()
                val new = PlaylistPositions.between(after, before2, end - start, random)
                for (i in start until end) {
                    val step = steps[i]
                    val register = PlaylistRegister(
                        list, step.entry.id, time = time, position = new[i - start],
                        song = if (step.known) items.getValue(step.entry.id).song else step.entry.song,
                    )
                    tooLong = tooLong || register.position.length > MAX_OWN_POSITION_LENGTH
                    put(register)
                    if (favorites && step.known) removeSame(register)
                }
                start = end
            }
            if (tooLong) respace(list, time)
        }

        // Was ein anderes Gerät entfernt hat und hier noch steht, bleibt darin, sonst sähe es beim nächsten Mal neu aus.
        locals[list] = before.copy(name = name, shown = entries.map { it.id }.distinct().filter { isKnown(it) || it in shown })
        return changed
    }

    private fun respace(list: String, time: SyncTimestamp) {
        val order = order(list)
        val positions = PlaylistPositions.between("", "", order.size, random)
        // Die eigenen von eben haben diese Zeit schon.
        order.forEachIndexed { i, register -> put(register.copy(position = positions[i], time = if (register.time < time) time else clock.now())) }
    }

    fun delete(list: String) {
        replace(list, "")
        if (merged[list]?.head != null) removeLocal(list)
    }

    fun replace(list: String, into: String) {
        val head = merged[list]?.head ?: return
        put(head.copy(deleted = true, joined = false, into = into, time = clock.now()))
    }

    fun restore(list: String) {
        if (!isAlive(list)) {
            val head = merged[list]?.head ?: return
            put(head.copy(deleted = false, joined = false, into = "", time = clock.now()))
        }
        val local = locals[list] ?: return
        locals[list] = local.copy(hidden = false)
        saveLocal(list)
    }

    companion object {
        const val FORMAT = "strawberrytag-sync-playlists"
        const val VERSION = 1L
        const val FILE_COUNT = 16
        /** Auf allen Geräten dieselbe Liste, ohne Kopf; jeder Titel ist nur einmal zu sehen. */
        const val FAVORITES = "favorites"
        const val DAY_MS = 24L * 60 * 60 * 1000
        private const val KEEP_REMOVED_MS = 30 * DAY_MS
        const val KEEP_DELETIONS_MS = 365 * DAY_MS
        private const val MAX_LISTS = 1000
        private const val MAX_ITEMS = 20_000
        private const val MAX_DEVICE_ROWS = 500_000
        private const val MAX_OWN_POSITION_LENGTH = 64

        /** `playlists-0` bis `playlists-f`. */
        val fileNames = (0 until FILE_COUNT).map { "playlists-" + it.toString(16) }

        /** Die Register einer Datei von [device]; beschädigte und fremde werden übergangen. */
        fun readFile(content: Map<String, Any?>, device: String): List<PlaylistRegister> = listOf("lists" to true, "items" to false).flatMap { (field, head) ->
            (content[field] as? List<*>).orEmpty().mapNotNull { (it as? Map<*, *>)?.let { map -> PlaylistRegister.fromMap(map, head) } }
        }.filter { it.time.device == device }

        /** Welche Zahlen zum längsten aufsteigenden Teil gehören; die anderen wurden verschoben. */
        internal fun longestAscending(numbers: List<Int>): BooleanArray {
            val tails = ArrayList<Int>() // Stelle der kleinsten letzten Zahl je Länge.
            val previous = IntArray(numbers.size) { -1 }
            for (i in numbers.indices) {
                val found = tails.binarySearch { numbers[it].compareTo(numbers[i]) }
                val at = if (found >= 0) found else -found - 1
                if (at > 0) previous[i] = tails[at - 1]
                if (at == tails.size) tails += i else tails[at] = i
            }
            val result = BooleanArray(numbers.size)
            var i = tails.lastOrNull() ?: -1
            while (i != -1) {
                result[i] = true
                i = previous[i]
            }
            return result
        }

        /** Die Einträge der Playlist: [target], und die nicht abgeglichenen hinter demselben Eintrag wie bisher. */
        fun arrange(current: List<String>, notSynced: Set<String>, target: List<String>): List<String> {
            val inTarget = target.toHashSet()
            val after = HashMap<String, MutableList<String>>()
            var previous = ""
            for (id in current) {
                if (id in inTarget) previous = id else if (id in notSynced) after.getOrPut(previous) { ArrayList() } += id
            }
            return after[""].orEmpty() + target.flatMap { listOf(it) + after[it].orEmpty() }
        }
    }
}
