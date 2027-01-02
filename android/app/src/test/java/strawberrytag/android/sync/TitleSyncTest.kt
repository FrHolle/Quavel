package strawberrytag.android.sync

import java.io.File
import java.nio.file.Files
import kotlin.random.Random
import kotlinx.coroutines.flow.MutableStateFlow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.resume.WorkInput
import strawberrytag.android.sync.SyncModulesTest.MemoryState

/** Bewertungen und Zähler, gleiche Fälle wie `tests/src/titlesync_test.cpp` am Desktop. */
class TitleSyncTest {
    private val ids = listOf("a", "b", "c").map { it.repeat(32) }
    private val dir = Files.createTempDirectory("quavel-sync").toFile()

    private class MemoryStorage : TitleStorage {
        val own = HashMap<Long, TitleStorage.Own>()
        val remote = HashMap<Pair<String, String>, TitleStorage.Remote>()
        override fun loadOwn() = own.toMap()
        override fun saveOwn(id: Long, own: TitleStorage.Own) { this.own[id] = own }
        override fun loadRemote() = remote.values.toList()
        override fun saveRemote(remote: TitleStorage.Remote) { this.remote[remote.deviceId to remote.record.uid] = remote }
    }

    private fun song(id: Long, title: String) = SyncSongs.LocalSong(id, "Album/$id.mp3", SongRef.of(WorkInput(
        title = title, album = "Album", albumArtist = "", artist = "Band", genre = "", track = id.toInt() % 100, disc = 0, durationMs = 182_000, fileName = "${id % 100}.mp3", folder = "Album",
    )))

    /** Ein Handy; die IDs seiner Titel sind auf jedem Gerät andere. */
    private inner class Phone(deviceId: String, private val offset: Long, val state: MemoryState = MemoryState(), val storage: MemoryStorage = MemoryStorage()) {
        var now = 1_798_812_000_000
        val clock = SyncClock(deviceId) { now }
        val songs = SyncSongs(state)
        val folder = SyncFolder(UntimedSyncDir(FileSyncDir(dir))).also { if (!it.exists()) it.create(null) else it.open() }
        var ratings = true
        var plays = true
        lateinit var store: TitleStore
        private lateinit var module: TitleSyncModule
        val preview get() = module.preview.value

        init {
            songs.update(listOf(song(offset + 1, "One"), song(offset + 2, "Two")))
            start()
        }

        fun start() {
            store = TitleStore(state, storage, songs, clock)
            module = TitleSyncModule(MutableStateFlow(store), { ratings }, { plays })
        }

        fun sync(): SyncModule.Result {
            now += 1000
            val result = module.run(folder, SyncModule.Context(clock.deviceId, null, "test"), SyncModule.Library(state, songs))
            assertTrue(result.errors.isEmpty())
            return result
        }

        fun join() {
            sync()
            module.confirm()
            sync()
        }

        fun changeDeviceId(deviceId: String) {
            clock.changeDeviceId(deviceId)
            state.forgetSeqs()
            module.deviceIdChanged(deviceId)
        }

        fun play(track: Int) = store.played(offset + track, now / 1000)
        fun rate(track: Int, value: Double) { now += 10; store.rate(listOf(offset + track), value) }
        fun stats(track: Int) = store.stats.value[offset + track] ?: SongStats()
    }

    @Suppress("UNCHECKED_CAST")
    private fun Map<String, Any?>.list(field: String) = (getValue(field) as List<Map<String, Any?>>).also { assertTrue(it.isNotEmpty()) }

    @Test fun sharedCases() {
        val file = listOf("../../tests/data/sync/title-stats.json", "../tests/data/sync/title-stats.json").map(::File).first { it.isFile }
        val cases = SyncJson.parseObject(file.readText())!!
        val song = mapOf("k" to listOf("meta:a|b|0|1|c|10"))
        fun record(field: String, value: Any?) = TitleRecord.fromMap(mapOf("id" to ids[0], "song" to song, field to value))!!
        fun number(value: Any?) = (value as? Number)?.toDouble() ?: 0.0
        for (case in cases.list("ratings")) {
            val ratings = (case["ratings"] as List<*>).map { record("rating", it).rating!! }
            for (list in listOf(ratings, ratings.reversed())) assertEquals(case["case"] as String, number(case["result"]), TitleStats.mergeRatings(list)?.value ?: 0.0, 1e-9)
        }
        for (case in cases.list("plays")) {
            val totals = TitleStats.mergePlays((case["plays"] as List<*>).map { record("plays", it).plays!! })
            assertEquals(case["case"] as String, case["result"], listOf(totals.plays, totals.skips, totals.lastPlayed))
        }
        for (case in cases.list("records")) {
            val name = case["case"] as String
            val record = TitleRecord.fromMap(case["record"] as Map<*, *>)
            assertEquals(name, case["valid"], record != null)
            assertEquals(name, case["rating"], record?.rating != null)
            assertEquals(name, case["plays"], record?.plays != null)
            // Wie gelesen geschrieben, egal in welcher Reihenfolge der Felder.
            if (name == "complete") assertEquals(SyncJson.parseObject(SyncJson.write(case["record"])), SyncJson.parseObject(SyncJson.write(record!!.toMap())))
        }
    }

    @Test fun worksWithoutSync() {
        val phone = Phone(ids[0], 100)
        phone.rate(1, 0.8)
        phone.play(1)
        phone.play(1)
        phone.store.rate(listOf(999), 1.0)
        phone.start()
        assertEquals(SongStats(0.8, 2, phone.now / 1000), phone.stats(1).copy(lastPlayed = phone.now / 1000))
        phone.rate(1, 0.0)
        assertEquals(0.0, phone.stats(1).rating, 0.0)
        assertFalse(102L in phone.store.stats.value)
    }

    @Test fun asksBeforeChangingAnything() {
        val a = Phone(ids[0], 100)
        a.play(1)
        a.rate(1, 1.0)
        a.join()
        val b = Phone(ids[1], 200)
        b.rate(2, 0.4)
        b.play(1)
        b.sync()
        assertEquals(TitleStore.Preview(ratings = true, plays = true, ratingsIn = 1, ratingsOut = 1, playsIn = 1, playsOut = 1), b.preview)
        assertEquals(SongStats(0.0, 1, b.now / 1000), b.stats(1).copy(lastPlayed = b.now / 1000))
        assertEquals(listOf(ids[0]), b.folder.otherDevices(ids[2]))
        b.join()
        assertNull(b.preview)
        assertEquals(2L, b.stats(1).plays)
        assertEquals(1.0, b.stats(1).rating, 0.0)
        a.sync()
        assertEquals(2L, a.stats(1).plays)
        assertEquals(0.4, a.stats(2).rating, 0.0)
    }

    @Test fun turnedOffKeepsWhatWasWritten() {
        val a = Phone(ids[0], 100)
        a.play(1)
        a.rate(1, 1.0)
        a.join()
        a.plays = false
        a.play(1)
        a.rate(1, 0.2)
        a.sync()
        val b = Phone(ids[1], 200)
        b.join()
        assertEquals(1L, b.stats(1).plays)
        assertEquals(0.2, b.stats(1).rating, 0.0)
        a.plays = true
        a.sync()
        b.sync()
        assertEquals(2L, b.stats(1).plays)
    }

    @Test fun takesOverAResetOfAComputer() {
        val phone = Phone(ids[0], 100)
        phone.play(1)
        phone.join()
        val epoch = SyncTimestamp(phone.now + 5, 0, ids[1])
        val record = TitleRecord("0123456789abcdef".repeat(2), song(1, "One").ref, plays = TitlePlays(epoch, base = 3))
        SyncDocument("titles-0", TitleStats.FORMAT, 1, mapOf("kind" to "desktop", "records" to listOf(record.toMap()))).writeOwn(phone.folder, ids[1], null, "test")
        phone.sync()
        assertEquals(3L, phone.stats(1).plays)
        phone.play(1)
        assertEquals(4L, phone.stats(1).plays)
        // Auch nach dem Neustart, und wenn die Datei des Computers verschwindet.
        File(dir, "${SyncFolder.ROOT}/devices/${ids[1]}").deleteRecursively()
        phone.start()
        phone.sync()
        assertEquals(4L, phone.stats(1).plays)
    }

    @Test fun copiedAppDataLosesNothing() {
        val a = Phone(ids[0], 100)
        a.play(1)
        a.join()
        val state = MemoryState().also { it.values += a.state.values; it.files += a.state.files; it.songs += a.state.songs }
        val storage = MemoryStorage().also { it.own += a.storage.own; it.remote += a.storage.remote }
        a.play(1)
        a.sync()
        val copy = Phone(ids[0], 100, state, storage)
        copy.play(1)
        assertTrue(copy.sync().profileCopied)
        copy.changeDeviceId(ids[1])
        assertFalse(copy.sync().profileCopied)
        copy.play(1)
        copy.sync()
        a.sync()
        assertEquals(copy.stats(1).plays, a.stats(1).plays)
        assertTrue(a.stats(1).plays >= 3)
        assertNotNull(a.folder.deviceFiles(ids[1]).keys.single())
    }

    @Test fun alwaysEndsTheSame() {
        for (seed in 1..20) {
            dir.deleteRecursively()
            dir.mkdirs()
            val random = Random(seed)
            val phones = ids.mapIndexed { i, id -> Phone(id, (i + 1) * 100L).also { it.join() } }
            val plays = LongArray(2)
            repeat(150) {
                val phone = phones.random(random)
                val track = random.nextInt(1, 3)
                when (random.nextInt(6)) {
                    0, 1 -> { phone.play(track); plays[track - 1]++ }
                    2 -> phone.rate(track, random.nextInt(0, 11) / 10.0)
                    3 -> phone.start()
                    else -> phone.sync()
                }
                phone.now += random.nextInt(5000)
            }
            repeat(2) { phones.forEach { it.sync() } }
            for (track in 1..2) for (phone in phones) {
                assertEquals("$seed", plays[track - 1], phone.stats(track).plays)
                assertEquals("$seed", phones[0].stats(track).rating, phone.stats(track).rating, 0.0006)
            }
        }
    }
}
