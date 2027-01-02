package strawberrytag.android.sync

import java.io.File
import java.nio.file.Files
import java.util.UUID
import kotlin.random.Random
import kotlinx.coroutines.flow.MutableStateFlow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.data.LocalPlaylist
import strawberrytag.android.data.PlaylistEdits.withFavorites
import strawberrytag.android.data.PlaylistEdits.withIds
import strawberrytag.android.data.PlaylistEntry
import strawberrytag.android.data.PlaylistFile
import strawberrytag.android.data.Song
import strawberrytag.android.sync.SyncModulesTest.MemoryState

/** Playlists, gleiche Fälle wie `tests/src/playlistsync_test.cpp` am Desktop. */
class PlaylistSyncTest {
    private val ids = listOf("a", "b", "c").map { it.repeat(32) }
    private val start = 1_798_812_000_000

    /** Eine UUID aus einer wiederholten Ziffer. */
    private fun id(c: Char) = listOf(8, 4, 4, 4, 12).joinToString("-") { c.toString().repeat(it) }
    private fun listId(name: String) = if (name == SyncPlaylists.FAVORITES) name else id(name[0])
    private fun ref(c: Char) = SongRef(listOf("meta:band|album|0|1|$c|10"), title = c.toString())

    /** Ein Gerät nur mit den Regeln. Seine Playlists zeigen immer, was es weiß. */
    private class Device(deviceId: String, now: () -> Long, random: (Long) -> Long) {
        val clock = SyncClock(deviceId, now)
        val lists = SyncPlaylists(clock, null, { it.title.firstOrNull()?.code?.toLong() }, random)
        val missing = HashSet<String>()

        fun edit(list: String, name: String, entries: List<SyncPlaylists.Entry>, unavailable: Set<String> = emptySet(), joining: Boolean = false) {
            if (lists.local(list) == null) lists.setLocal(list, PlaylistStorage.Local(list, name))
            missing += unavailable
            lists.takeLocal(list, name, entries, missing, joining)
        }

        fun write() = List(SyncPlaylists.FILE_COUNT, lists::ownFile)

        fun read(files: Map<String, List<Map<String, Any?>>>) {
            for ((device, contents) in files) if (device != clock.deviceId) contents.forEachIndexed { i, content -> lists.takeIn(device, i, SyncPlaylists.readFile(content, device)) }
            project()
        }

        fun project() {
            for (list in lists.locals().keys) lists.findTwin(list)?.let { lists.replace(list, it) }
            for (list in lists.lists + lists.locals().keys) {
                if (!lists.isAlive(list)) lists.removeLocal(list)
                else lists.setLocal(list, PlaylistStorage.Local(list, lists.name(list), shown = lists.target(list).map { it.id }.filter { it !in missing }))
            }
        }

        fun entries(list: String): List<SyncPlaylists.Entry> {
            val songs = lists.target(list).associate { it.id to it.song }
            return lists.local(list)?.shown.orEmpty().map { SyncPlaylists.Entry(it, songs[it]) }
        }

        fun everything() = lists.lists.filter(lists::isAlive).map { list -> "$list ${lists.name(list)}: " + lists.target(list).joinToString(" ") { "${it.id}=${it.song.title}" } }
    }

    private val cases by lazy {
        SyncJson.parseObject(listOf("../../tests/data/sync/playlists.json", "../tests/data/sync/playlists.json").map(::File).first { it.isFile }.readText())!!
    }

    @Suppress("UNCHECKED_CAST")
    private fun cases(field: String) = (cases.getValue(field) as List<Map<String, Any?>>).also { assertTrue(it.isNotEmpty()) }

    @Test fun sharedPositions() {
        for (case in cases("positions")) {
            val result = PlaylistPositions.between(case["after"] as String, case["before"] as String, (case["count"] as Long).toInt()) { 0 }
            assertEquals(case["case"] as String, case["result"], result)
        }
    }

    @Test fun sharedRegisters() {
        for (case in cases("registers")) {
            val name = case["case"] as String
            val head = case["head"] as Boolean
            val register = PlaylistRegister.fromMap(case["register"] as Map<*, *>, head)
            assertEquals(name, case["valid"], register != null)
            if (register != null) assertEquals(name, register, PlaylistRegister.fromMap(SyncJson.parseObject(SyncJson.write(register.toMap()))!!, head))
        }
    }

    /** „abc“ sind Einträge mit den Titeln a, b und c, ["1=b"] ist der Eintrag 1 mit dem Titel b. */
    private fun readEntries(value: Any?) =
        if (value is String) value.map { SyncPlaylists.Entry(id(it), ref(it)) } else (value as List<*>).map { SyncPlaylists.Entry(id((it as String)[0]), ref(it[2])) }

    @Test fun sharedEdits() {
        for (case in cases("edits")) {
            val title = case["case"] as String
            var now = start
            // Jedes Gerät fängt am Ende einer Liste woanders an.
            val devices = listOf("a", "b", "c").associateWith { Device(it.repeat(32), { now }) { bound -> bound * (it[0] - 'a') / 3 } }
            val files = HashMap<String, List<Map<String, Any?>>>()
            fun sync() = repeat(2) {
                for (device in devices.values) files[device.clock.deviceId] = device.write()
                devices.values.forEach { it.read(files) }
            }
            for (step in case["steps"] as List<*>) {
                step as List<*>
                now += 10
                if (step[0] == "sync") { sync(); continue }
                if (step[0] == "wait") { now += step[1] as Long; continue }
                val device = devices.getValue(step[1] as String)
                val list = listId(step.getOrNull(2) as? String ?: "0")
                when (val action = step[0]) {
                    "edit" -> device.edit(list, step[3] as String, readEntries(step[4]), (step.getOrNull(5) as? String).orEmpty().map(::id).toSet())
                    "join" -> device.edit(list, step[3] as String, readEntries(step[4]), joining = true)
                    "remove_song" -> device.edit(list, "", device.entries(list).filter { it.song!!.title != step[3] })
                    "delete" -> device.lists.delete(list)
                    "restore" -> device.lists.restore(list)
                    "write" -> files[device.clock.deviceId] = device.write()
                    "read" -> device.read(files)
                    "clean", "stale" -> { device.lists.clean(action == "stale"); device.project() }
                    else -> error(action.toString())
                }
            }
            now += 10
            sync()
            val expected = (case["result"] as Map<*, *>).entries.associate { listId(it.key as String) to it.value as Map<*, *> }
            for ((name, device) in devices) {
                val where = "$title, $name"
                assertEquals(where, expected.keys, device.lists.lists.filter(device.lists::isAlive).toSet())
                for ((list, result) in expected) {
                    assertEquals(where, result["name"], device.lists.name(list))
                    val target = device.lists.target(list)
                    val items = target.map { it.id[0] }.joinToString("")
                    result["items"]?.let { assertEquals(where, it, items) }
                    result["any"]?.let { assertTrue("$where: $items", items in it as List<*>) }
                    result["songs"]?.let { songs -> assertEquals(where, songs, target.map { it.song.title }.let { if (result["sorted"] == true) it.sorted() else it }) }
                }
                assertEquals(where, devices.getValue("a").everything(), device.everything())
            }
        }
    }

    /** Was auch in welcher Reihenfolge geschieht, am Ende haben alle Geräte dasselbe. */
    @Test fun addsTheNewNamesOfSongs() {
        var now = start
        val a = Device(ids[0], { now }) { it / 2 }
        val b = Device(ids[1], { now }) { it / 2 }
        a.edit(id('1'), "Road", listOf(SyncPlaylists.Entry(id('2'), ref('x'))))
        b.read(mapOf(ids[0] to a.write()))
        val time = a.lists.latestTimestamp

        now += 10
        val before = a.write()
        a.lists.updateSongs { null }
        assertEquals(before, a.write())
        a.lists.updateSongs { ref('y') }
        val after = a.write()
        a.lists.updateSongs { ref('y') }
        assertEquals(after, a.write())
        assertEquals(time, a.lists.latestTimestamp)
        b.read(mapOf(ids[0] to after))
        val song = b.lists.target(id('1')).single().song
        assertEquals("y", song.title)
        assertEquals(ref('y').keys + ref('x').keys, song.keys)
        // Die Einträge anderer Geräte gehören ihnen.
        val own = b.write()
        b.lists.updateSongs { ref('z') }
        assertEquals(own, b.write())
    }

    @Test fun allDevicesComeToTheSameResult() {
        for (seed in 1..300) {
            val random = Random(seed)
            var now = start
            val devices = List(random.nextInt(2, 5)) { i -> Device(('a' + i).toString().repeat(32), { now }) { random.nextLong(it) } }
            val arrived = devices.map { HashMap<String, List<Map<String, Any?>>>() }
            var nextSong = 0
            fun newEntry() = SyncPlaylists.Entry(UUID(random.nextLong(), random.nextLong()).toString(), ref('A' + nextSong++ % 20))
            for (step in 0 until 60) {
                now += random.nextInt(5)
                val index = random.nextInt(devices.size)
                val device = devices[index]
                val list = if (random.nextInt(5) == 0) SyncPlaylists.FAVORITES else id('1' + random.nextInt(3))
                when (random.nextInt(8)) {
                    0 -> devices.random(random).let { if (it !== device) arrived[index][it.clock.deviceId] = it.write() }
                    1 -> device.read(arrived[index])
                    2 -> if (list != SyncPlaylists.FAVORITES && random.nextInt(3) == 0 && device.lists.local(list) != null) device.lists.delete(list)
                    // Eine gelöschte Liste wird nie unter ihrer alten ID neu angelegt.
                    else -> if (device.lists.local(list) != null || device.lists.name(list).isEmpty()) {
                        val entries = device.entries(list).toMutableList()
                        when (random.nextInt(4)) {
                            0 -> if (entries.isNotEmpty()) entries.removeAt(random.nextInt(entries.size))
                            1 -> if (entries.size > 1) entries.add(random.nextInt(entries.size), entries.removeAt(random.nextInt(entries.size)))
                            2 -> entries.add(random.nextInt(entries.size + 1), newEntry())
                            else -> entries += listOf(newEntry(), newEntry())
                        }
                        val name = when {
                            list == SyncPlaylists.FAVORITES -> ""
                            random.nextInt(10) == 0 -> "Name $step"
                            device.lists.local(list) != null -> device.lists.name(list)
                            else -> "New"
                        }
                        device.edit(list, name, entries)
                        val wanted = entries.map { it.id }
                        // Was hier daraus gemacht wurde, ist genau das.
                        if (list != SyncPlaylists.FAVORITES) assertEquals(wanted, device.lists.target(list).map { it.id })
                        assertEquals(wanted, device.lists.local(list)!!.shown)
                    }
                }
            }
            now += 1000
            repeat(2) {
                val files = devices.associate { it.clock.deviceId to it.write() }
                devices.forEach { it.read(files) }
            }
            for (device in devices) assertEquals("$seed", devices[0].everything(), device.everything())
            val files = devices.associate { it.clock.deviceId to it.write() }
            devices.forEach { it.read(files) }
            for (device in devices) assertEquals("$seed", files[device.clock.deviceId], device.write())
        }
    }

    private val dir = Files.createTempDirectory("quavel-sync").toFile()

    private class MemoryStorage : PlaylistStorage {
        val rows = HashMap<Triple<String, String, String>, PlaylistStorage.Row>()
        val locals = HashMap<String, PlaylistStorage.Local>()
        override fun loadRows() = rows.values.toList()
        override fun loadLocals() = locals.toMap()
        override fun saveRow(row: PlaylistStorage.Row) { rows[Triple(row.device, row.register.list, row.register.item)] = row }
        override fun removeRow(device: String, list: String, item: String) { rows -= Triple(device, list, item) }
        override fun saveLocal(list: String, local: PlaylistStorage.Local) { locals[list] = local }
        override fun removeLocal(list: String) { locals -= list }
    }

    private class MemoryPlaylists : PlaylistAccess {
        override val lists = MutableStateFlow(emptyList<LocalPlaylist>().withFavorites())
        override var lost = false
        var saves = true
        /** Einmal kurz vor dem Ersetzen. */
        var meanwhile: (() -> Unit)? = null
        override fun snapshot() = lists.value.withIds().also { if (it != lists.value) lists.value = it }.let { lists.value }
        override fun replace(old: List<LocalPlaylist>, new: List<LocalPlaylist>): Boolean {
            meanwhile?.let { meanwhile = null; it() }
            if (lists.value !== old) return false
            lists.value = new
            return true
        }
        override fun flush() = saves
    }

    /** Ohne den Konstruktor: `android.net.Uri` gibt es auf der JVM nicht. */
    private fun song(id: Long, title: String): Song {
        val unsafe = Class.forName("sun.misc.Unsafe").getDeclaredField("theUnsafe").apply { isAccessible = true }.get(null)
        val song = unsafe.javaClass.getMethod("allocateInstance", Class::class.java).invoke(unsafe, Song::class.java) as Song
        mapOf(
            "id" to id, "title" to title, "artist" to "Band", "album" to "Album", "albumArtist" to "", "genre" to "", "composer" to "",
            "durationMs" to 182_000L, "displayName" to "$title.mp3", "relativePath" to "Music/Album/", "mimeType" to "audio/mpeg",
        ).forEach { (name, value) -> Song::class.java.getDeclaredField(name).apply { isAccessible = true }.set(song, value) }
        return song
    }

    /** Ein Handy mit der App-Seite; die IDs seiner Titel sind auf jedem Gerät andere. */
    private inner class Phone(deviceId: String, private val offset: Long, titles: String = "abcdef", val state: MemoryState = MemoryState(), val storage: MemoryStorage = MemoryStorage(), val playlists: MemoryPlaylists = MemoryPlaylists()) {
        var now = start
        val clock = SyncClock(deviceId) { now }
        val songs = SyncSongs(state)
        val folder = SyncFolder(UntimedSyncDir(FileSyncDir(dir))).also { if (!it.exists()) it.create(null) else it.open() }
        var library = emptyList<Song>()
        lateinit var module: PlaylistSyncModule

        init {
            have(titles)
            restart()
        }

        fun have(titles: String) {
            library = titles.map { song(offset + it.code, it.toString()) }
            songs.update(library.map { it.toLocalSong() })
        }

        fun restart() {
            module = PlaylistSyncModule(playlists, { library }, { storage }, { true }).also { it.attach(clock) }
        }

        fun sync(): SyncModule.Result {
            now += 1000
            val result = module.run(folder, SyncModule.Context(clock.deviceId, null, "test"), SyncModule.Library(state, songs))
            assertTrue(result.errors.isEmpty())
            return result
        }

        fun join() {
            sync()
            assertNotNull(module.preview.value)
            module.confirm()
            sync()
        }

        fun entry(title: Char) = PlaylistEntry(library.first { it.title == title.toString() })
        fun create(name: String, titles: String) = UUID.randomUUID().toString().also { id ->
            playlists.lists.value += LocalPlaylist(id, name, titles.map(::entry))
            playlists.snapshot()
        }
        fun edit(id: String, change: (List<PlaylistEntry>) -> List<PlaylistEntry>) {
            now += 10
            playlists.lists.value = playlists.lists.value.map { if (it.id == id) it.copy(entries = change(it.entries)) else it }.withIds()
        }
        fun idOf(name: String) = playlists.lists.value.first { it.name == name }.id
        fun remove(name: String, everywhere: Boolean) {
            now += 10
            val id = idOf(name)
            module.deleting(id, everywhere)
            playlists.lists.value = playlists.lists.value.filterNot { it.id == id }
        }
        fun show() = playlists.lists.value.associate { (if (it.isFavorites) "*" else it.name) to it.entries.joinToString("") { e -> e.title } }
    }

    private fun exchange(vararg phones: Phone) = repeat(2) {
        val now = phones.maxOf { it.now }
        phones.forEach { it.now = now; it.sync() }
    }

    @Test fun asksBeforeChangingAnything() {
        val a = Phone(ids[0], 100)
        a.create("Road", "abc")
        a.edit(LocalPlaylist.FAVORITES) { listOf(a.entry('a')) }
        a.join()
        val b = Phone(ids[1], 1000, "ab")
        b.create("Mine", "ba")
        b.sync()
        assertEquals(PlaylistSyncModule.Preview(listsIn = 1, listsOut = 1, missing = 1), b.module.preview.value)
        assertEquals(mapOf("*" to "", "Mine" to "ba"), b.show())
        assertTrue(b.folder.deviceFiles(ids[1]).isEmpty())
        b.join()
        assertNull(b.module.preview.value)
        // Der fehlende Titel steht an seiner Stelle.
        assertEquals(mapOf("*" to "a", "Mine" to "ba", "Road" to "abc"), b.show())
        exchange(a, b)
        assertEquals(mapOf("*" to "a", "Road" to "abc", "Mine" to "ba"), a.show())
    }

    @Test fun putsChangesTogether() {
        val a = Phone(ids[0], 100)
        val b = Phone(ids[1], 1000, "abcde")
        a.create("Road", "abc")
        a.join()
        b.join()
        val before = b.playlists.lists.value
        b.sync()
        assertTrue("Nichts neu, also keine Änderung", before === b.playlists.lists.value)
        a.edit(a.idOf("Road")) { it.drop(1) + a.entry('f') }
        b.edit(b.idOf("Road")) { listOf(b.entry('d')) + it }
        exchange(a, b)
        assertEquals("dbcf", a.show()["Road"])
        assertEquals("dbcf", b.show()["Road"])
        // Der Titel kommt auf das Gerät.
        assertEquals("", b.playlists.lists.value.last().entries.last().path)
        b.have("abcdef")
        b.sync()
        assertEquals(1000L + 'f'.code, b.playlists.lists.value.last().entries.last().id)
        // Und verschwindet wieder: Fehlen ist nie Löschen.
        b.have("abc")
        exchange(b, a)
        assertEquals("dbcf", a.show()["Road"])
        assertEquals("dbcf", b.show()["Road"])
    }

    @Test fun keepsAChangeMadeDuringTheSync() {
        val a = Phone(ids[0], 100)
        val b = Phone(ids[1], 1000)
        a.create("Road", "abc")
        a.join()
        b.join()
        a.edit(a.idOf("Road")) { it.drop(1) }
        a.sync()
        b.playlists.meanwhile = { b.edit(b.idOf("Road")) { it + b.entry('d') } }
        b.sync()
        assertEquals("bcd", b.show()["Road"])
        exchange(a, b)
        assertEquals("bcd", a.show()["Road"])
    }

    @Test fun removesOnlyHereOrEverywhere() {
        val a = Phone(ids[0], 100)
        val b = Phone(ids[1], 1000)
        a.create("Road", "abc")
        a.create("Work", "de")
        a.join()
        b.join()
        b.remove("Road", everywhere = false)
        b.remove("Work", everywhere = true)
        exchange(b, a)
        assertEquals(mapOf("*" to "", "Road" to "abc"), a.show())
        assertEquals(mapOf("*" to ""), b.show())
        assertEquals(listOf("Road" to false, "Work" to true), b.module.removed.value.map { it.name to it.deleted })
        assertEquals(listOf("Work" to true), a.module.removed.value.map { it.name to it.deleted })
        b.module.removed.value.forEach { b.module.restore(it.list) }
        exchange(b, a)
        assertEquals(mapOf("*" to "", "Road" to "abc", "Work" to "de"), b.show())
        assertEquals(b.show(), a.show())
        assertTrue(b.module.removed.value.isEmpty())
    }

    @Test fun putsTheSamePlaylistsTogether() {
        val a = Phone(ids[0], 100)
        val b = Phone(ids[1], 1000)
        a.create("Road", "abc")
        b.create("Road", "abc")
        val playlist = b.idOf("Road")
        a.join()
        b.join()
        exchange(a, b)
        assertEquals(mapOf("*" to "", "Road" to "abc"), a.show())
        assertEquals(a.show(), b.show())
        assertEquals(playlist, b.idOf("Road"))
        b.edit(playlist) { it.reversed() }
        exchange(b, a)
        assertEquals("cba", a.show()["Road"])
    }

    /** Beide haben bestätigt, bevor die Dateien beim anderen ankamen. */
    @Test fun putsTheSamePlaylistsTogetherLater() {
        val a = Phone(ids[0], 100)
        val b = Phone(ids[1], 1000)
        a.create("Road", "abc")
        b.create("Road", "abc")
        a.sync()
        b.sync()
        a.module.confirm()
        b.module.confirm()
        a.sync()
        val away = File(dir.parentFile, "${dir.name}-away")
        val files = File(dir, "Strawberrytag-Sync").walkTopDown().filter { it.isDirectory && it.name == ids[0] }.single()
        assertTrue(files.renameTo(away))
        b.sync()
        assertTrue(away.renameTo(files))
        exchange(a, b)
        assertEquals(mapOf("*" to "", "Road" to "abc"), a.show())
        assertEquals(a.show(), b.show())
    }

    @Test fun nothingIsRemovedAfterACrashOrWithoutTheFile() {
        val a = Phone(ids[0], 100)
        val b = Phone(ids[1], 1000)
        a.create("Road", "abc")
        a.edit(LocalPlaylist.FAVORITES) { listOf(a.entry('f')) }
        a.join()
        b.join()
        a.edit(a.idOf("Road")) { it + a.entry('d') }
        a.sync()
        // Die Playlists lassen sich nicht speichern, dann stürzt die App ab.
        val before = b.playlists.lists.value
        b.playlists.saves = false
        b.sync()
        b.playlists.lists.value = before
        b.playlists.saves = true
        b.restart()
        exchange(b, a)
        assertEquals("abcd", a.show()["Road"])
        assertEquals("abcd", b.show()["Road"])

        b.playlists.lists.value = emptyList<LocalPlaylist>().withFavorites()
        b.playlists.lost = true
        b.restart()
        exchange(b, a)
        assertEquals(mapOf("*" to "f", "Road" to "abcd"), a.show())
        assertEquals(a.show(), b.show())
    }

    @Test fun copiedAppData() {
        val a = Phone(ids[0], 100)
        a.create("Road", "abc")
        a.join()
        val state = MemoryState().also { it.values += a.state.values; it.files += a.state.files; it.songs += a.state.songs }
        val storage = MemoryStorage().also { it.rows += a.storage.rows; it.locals += a.storage.locals }
        val copy = Phone(ids[0], 100, state = state, storage = storage, playlists = MemoryPlaylists().also { it.lists.value = a.playlists.lists.value })
        a.edit(a.idOf("Road")) { it.drop(1) }
        a.sync()
        copy.edit(copy.idOf("Road")) { it + copy.entry('d') }
        copy.now = a.now
        assertTrue(copy.sync().profileCopied)
        copy.clock.changeDeviceId(ids[2])
        copy.state.forgetSeqs()
        copy.module.deviceIdChanged(ids[2])
        assertFalse(copy.sync().profileCopied)
        exchange(copy, a)
        assertEquals(mapOf("*" to "", "Road" to "bcd"), a.show())
        assertEquals(a.show(), copy.show())
    }

    @Test fun playlistFileKeepsTheIds() {
        val lists = listOf(LocalPlaylist("x", "Road", listOf(PlaylistEntry(1, "p", "t", "a", 5), PlaylistEntry(1, "p", "t", "a", 5)))).withIds()
        assertEquals(2, lists[0].entries.map { it.uid }.toSet().size)
        assertEquals(lists, PlaylistFile.fromJson(PlaylistFile.toJson(lists)))
        assertEquals(lists, lists.withIds())
        // Doppelte und fremde Kennungen werden ersetzt, die erste bleibt.
        val twice = listOf(lists[0], lists[0].copy(id = "y")).withIds()
        assertEquals(lists[0], twice[0])
        assertEquals(4, twice.flatMap { it.entries }.map { it.uid }.toSet().size)
    }
}
