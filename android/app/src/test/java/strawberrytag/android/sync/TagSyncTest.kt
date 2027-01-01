package strawberrytag.android.sync

import java.io.File
import java.nio.file.Files
import kotlinx.coroutines.flow.MutableStateFlow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.resume.WorkInput
import strawberrytag.android.resume.WorkKey
import strawberrytag.android.sync.SyncModulesTest.MemoryState

/** Aufzeichnen der Tag-Änderungen am Handy und ihr Weg in den Sync-Ordner. */
class TagSyncTest {
    private val devA = "a".repeat(32)
    private val devB = "b".repeat(32)
    private val devC = "c".repeat(32)
    private val root = Files.createTempDirectory("quavel-tags").toFile()
    private val day = 24L * 60 * 60 * 1000

    private class MemoryStorage : TagChangeStorage {
        // Als Text, wie in der Datenbank.
        val fields = HashMap<Pair<Long, String>, String>()
        val songs = HashMap<Long, String>()
        override fun loadFields() = fields.entries.groupBy({ it.key.first }, { it.key.second to TagChangeJson.stateFromText(it.value)!! }).mapValues { it.value.toMap() }
        override fun saveField(id: Long, field: String, state: TagFieldState) { fields[id to field] = TagChangeJson.toText(state) }
        override fun loadSongs() = songs.mapValues { TagChangeJson.infoFromText(it.value)!! }
        override fun saveSong(id: Long, info: TagChangeStorage.SongInfo) { songs[id] = TagChangeJson.toText(info) }
    }

    private fun input(title: String, file: String = "01.mp3") = WorkInput(
        title = title, album = "Album", albumArtist = "", artist = "Band", genre = "", track = 1, disc = 0, durationMs = 182_000, fileName = file, folder = "Album",
    )

    private fun key(title: String) = WorkKey.metaKey(input(title))

    private inner class Phone(deviceId: String) {
        var now = 1_798_812_000_000
        val clock = SyncClock(deviceId) { now }
        val state = MemoryState()
        val storage = MemoryStorage()
        val songs = SyncSongs(state)
        val journal = TagJournal(File(root, "journal-$deviceId"))
        val folder = SyncFolder(FileSyncDir(root)).also { if (!it.exists()) it.create(null) else it.open() }
        /** Die Musikdatei. */
        var tags = mapOf("title" to listOf("One"), "artist" to listOf("Band"), "genre" to listOf("Rock", "Pop"), "track" to listOf("1/9"), "year" to emptyList(), "lyrics" to emptyList())
        var file = "01"
        lateinit var store: TagChangeStore
        lateinit var module: TagSyncModule

        init {
            scan()
            start()
        }

        fun scan() = songs.update(listOf(SyncSongs.LocalSong(7, "Album/$file.mp3", SongRef.of(input(tags.getValue("title").firstOrNull().orEmpty(), "$file.mp3")))))

        fun start() {
            store = TagChangeStore(state, storage, songs, clock)
            module = TagSyncModule(MutableStateFlow(store), { true }, { it.absorb(journal) { TagSyncFields.of(tags, file) } })
            module.attach(clock)
        }

        private fun current() = input(tags.getValue("title").firstOrNull().orEmpty(), "$file.mp3")

        /** Wie `TagIO.write`, [stop] bricht an dieser Stelle ab: „tags“, „name“ oder mit „crash“ vor dem Ende, als wäre die App beendet. */
        fun write(changes: Map<String, String>, cover: String? = null, name: String? = null, stop: String? = null, crash: Boolean = false, collectionId: Long = 7) {
            now += 1000
            val target = if (crash) TagJournal(File(root, "journal-${clock.deviceId}")) else journal
            val all = if (name == null) changes else changes + ("filename" to name)
            val recording = target.begin(collectionId, current(), all, cover)
            try {
                val after = tags + changes.mapValues { if (it.value.isEmpty()) emptyList() else listOf(it.value) }
                if (changes.isNotEmpty() || cover != null) {
                    recording.planTags(tags, after)
                    if (stop == "tags") return
                    tags = after
                    recording.tagsWritten()
                }
                if (name != null) {
                    recording.planName(name)
                    if (stop == "name") return
                    file = name
                    recording.renamed(name)
                }
            } finally {
                if (!crash) recording.finish()
            }
        }

        fun absorb() = store.absorb(journal) { TagSyncFields.of(tags, file) }
        fun own() = store.ownChanges()
        fun fields(): Map<String, Pair<List<List<String>>, List<String>>> { absorb(); return own().singleOrNull()?.fields.orEmpty().mapValues { it.value.old to it.value.value } }
        fun context() = SyncModule.Context(clock.deviceId, null, "test")
        fun sync(): SyncModule.Result { now += 1000; return module.run(folder, context(), SyncModule.Library(state, songs)) }

        fun read(deviceId: String, name: String): SyncDocument? =
            folder.readDeviceFile(deviceId, name, null)?.let { SyncDocument.decode(it, deviceId, name, if (name == "tags") TagChangeList.CHANGES_FORMAT else TagChangeList.ACKS_FORMAT, 1) }
        fun changes(deviceId: String = clock.deviceId) = read(deviceId, "tags")?.let { TagChangeList.changesFromMap(it.content, deviceId)!!.records }
        fun acks(deviceId: String = clock.deviceId) = read(deviceId, "tags-ack")?.let { TagChangeList.acksFromMap(it.content)!!.records }
    }

    private fun values(vararg values: String) = values.toList()

    @Test fun recordsOnlyWhatChanged() {
        val phone = Phone(devA)
        phone.write(mapOf("title" to "Two", "artist" to "Band", "track" to "2", "genre" to "Pop"))
        assertEquals(
            mapOf(
                "title" to (listOf(values("One")) to values("Two")),
                "position" to (listOf(values("1", "")) to values("2", "")),
                "genre" to (listOf(values("Rock", "Pop")) to values("Pop")),
            ),
            phone.fields(),
        )
        assertTrue(phone.journal.entries().isEmpty())
        phone.write(mapOf("artist" to "Band"))
        assertTrue(phone.journal.entries().isEmpty())

        // Zweimal geändert, ohne dass die Bibliothek den Zwischenstand gesehen hat: Er ist trotzdem dabei.
        phone.write(mapOf("title" to "Three"), name = "03")
        val fields = phone.fields()
        assertEquals(listOf(values("One"), values("Two")) to values("Three"), fields["title"])
        assertEquals(listOf(values("01")) to values("03"), fields["filename"])
        phone.scan()
        val change = phone.own().single()
        assertEquals(key("Three"), change.song.keys.first())
        assertTrue(change.song.keys.containsAll(listOf(key("One"))))
        assertEquals(listOf("album/03.mp3", "album/01.mp3"), change.song.files)
        assertEquals(1, change.ids.size)
    }

    @Test fun recordsWhatWasReallyWritten() {
        val phone = Phone(devA)
        // Schreibfehler: nichts.
        phone.write(mapOf("title" to "Two"), cover = "set", name = "02", stop = "tags")
        assertTrue(phone.fields().isEmpty())
        assertTrue(phone.journal.entries().isEmpty())
        // Die Tags sind geschrieben, das Umbenennen scheitert.
        phone.write(mapOf("title" to "Two"), name = "02", stop = "name")
        assertEquals(setOf("title"), phone.fields().keys)
        // Nur das Cover.
        phone.write(emptyMap(), cover = "removed")
        phone.absorb()
        assertEquals(true, phone.own().single().cover?.removed)
    }

    @Test fun survivesACrash() {
        val phone = Phone(devA)
        phone.write(mapOf("title" to "Two"), stop = "tags", crash = true)
        assertEquals(1, phone.journal.entries().size)
        assertTrue(phone.fields().isEmpty())
        assertTrue(phone.journal.entries().isEmpty())

        phone.write(mapOf("title" to "Two"), name = "02", stop = "name", crash = true)
        assertEquals(setOf("title"), phone.fields().keys)

        phone.write(mapOf("title" to "Three"), name = "03", crash = true)
        assertEquals(setOf("title", "filename"), phone.fields().keys)

        // Ein halber Eintrag wird verworfen.
        File(root, "journal-$devA/000000000000001.json").writeText("{\"collection_id\":7")
        assertTrue(phone.journal.entries().isEmpty())
        assertEquals(0, File(root, "journal-$devA").list()!!.count { it.endsWith(".json") })
    }

    @Test fun doesNotTouchAWriteInProgress() {
        val phone = Phone(devA)
        val recording = phone.journal.begin(7, input("One"), mapOf("title" to "Two"), null)
        recording.planTags(phone.tags, phone.tags + ("title" to values("Two")))
        recording.tagsWritten()
        recording.planName("02")
        assertTrue(phone.journal.entries().isEmpty())
        recording.finish()
        assertEquals(1, phone.journal.entries().size)
        assertEquals(setOf("title"), phone.fields().keys)
    }

    @Test fun waitsForTheLibrary() {
        val phone = Phone(devA)
        phone.write(mapOf("title" to "Two"), collectionId = 8)
        assertTrue(phone.fields().isEmpty())
        assertEquals(1, phone.journal.entries().size)
        phone.songs.update(listOf(SyncSongs.LocalSong(8, "Album/08.mp3", SongRef.of(input("Two", "08.mp3")))))
        assertEquals(setOf("title"), phone.fields().keys)

        // Ein gelöschter Titel bleibt nicht für immer.
        phone.write(mapOf("title" to "Three"), collectionId = 9)
        phone.absorb()
        assertEquals(1, phone.journal.entries().size)
        phone.now = System.currentTimeMillis() + 31 * day
        phone.absorb()
        assertTrue(phone.journal.entries().isEmpty())
    }

    @Test fun lyricsShareOneField() {
        val phone = Phone(devA)
        phone.write(mapOf("lyrics" to "Text"))
        phone.write(mapOf("lyrics" to "[00:01.00]Text"))
        var fields = phone.fields()
        // Der einfache Text ist verdrängt, nicht gelöscht.
        assertEquals(values("Text"), fields.getValue("lyrics").second)
        assertEquals(values("[00:01.00]Text"), fields.getValue("synced_lyrics").second)
        phone.write(mapOf("lyrics" to ""))
        fields = phone.fields()
        assertEquals(values("Text"), fields.getValue("lyrics").second)
        assertEquals(values(), fields.getValue("synced_lyrics").second)
    }

    @Test fun valuesThatCannotBeSent() {
        val phone = Phone(devA)
        phone.write(mapOf("year" to "2004"))
        assertEquals(setOf("year"), phone.fields().keys)
        phone.write(mapOf("year" to "ca. 2004"))
        assertTrue(phone.fields().isEmpty())
        phone.write(mapOf("year" to "2005"))
        assertEquals(listOf(values()) to values("2005"), phone.fields()["year"])
    }

    @Test fun listsAndAcks() {
        val a = Phone(devA)
        val b = Phone(devB)
        a.sync()
        // Ohne Änderungen nur die Quittungen: Das Gerät nimmt teil.
        assertNull(a.changes())
        assertEquals(emptyList<TagAck>(), a.acks())
        b.sync()

        a.write(mapOf("title" to "Two"))
        assertTrue(a.sync().errors.isEmpty())
        val change = a.changes()!!.single()
        assertEquals(values("Two"), change.fields.getValue("title").value)
        b.sync()
        assertEquals(listOf(change), b.module.remote.value[devA])
        assertEquals(emptyList<TagAck>(), b.acks())

        // Nichts Neues, nichts geschrieben.
        val seq = a.read(devA, "tags")!!.seq
        a.sync()
        assertEquals(seq, a.read(devA, "tags")!!.seq)

        // Nach einem Neustart ist alles wieder da.
        a.start()
        assertEquals(listOf(change), a.own())

        // Erst wenn alle quittiert haben, entfällt die Änderung. Eine Quittung für eine andere Fassung zählt nicht.
        val stamp = change.fields.getValue("title").stamp
        fun ack(stamp: TagStamp) = TagAck(devA, change.ids.first(), mapOf("title" to TagAck.Field(stamp, TagAckResult.APPLIED)))
        fun writeAcks(phone: Phone, device: String, seq: Long, acks: List<TagAck>) =
            SyncDocument("tags-ack", TagChangeList.ACKS_FORMAT, seq, TagChangeList.acksToMap(acks)).writeOwn(phone.folder, device, null, "test")
        writeAcks(a, devC, 1, listOf(ack(stamp)))
        a.sync()
        assertEquals(1, a.changes()!!.size)
        writeAcks(a, devB, 50, listOf(ack(stamp + SyncTimestamp(a.now, 0, devA))))
        a.sync()
        assertEquals(1, a.changes()!!.size)
        writeAcks(a, devB, 51, listOf(ack(stamp)))
        a.sync()
        assertEquals(emptyList<TagChange>(), a.changes())
        // Der Stand bleibt.
        assertEquals(stamp, a.store.fieldState(1, "title").stamp)
    }

    @Test fun oldChangesEnd() {
        val a = Phone(devA)
        val b = Phone(devB)
        b.sync()
        a.write(mapOf("title" to "Two"), cover = "set")
        a.sync()
        a.now += 91 * day
        a.sync()
        // Ohne jede Quittung bleibt sie, nur der Hinweis auf das Cover nicht.
        val change = a.changes()!!.single()
        assertNull(change.cover)
        val ack = TagAck(devA, change.ids.first(), mapOf("title" to TagAck.Field(change.fields.getValue("title").stamp, TagAckResult.DECLINED)))
        SyncDocument("tags-ack", TagChangeList.ACKS_FORMAT, 1, TagChangeList.acksToMap(listOf(ack))).writeOwn(a.folder, devC, null, "test")
        a.sync()
        assertEquals(emptyList<TagChange>(), a.changes())
    }

    @Test fun acknowledgesKnownVersions() {
        val a = Phone(devA)
        a.write(mapOf("title" to "Two"))
        a.sync()
        val own = a.changes()!!.single()
        // Ein anderes Gerät hat die Fassung übernommen und bietet sie unter derselben Kennung an, dazu eine neue.
        val version = own.fields.getValue("title").copy(deviceId = devB, stamp = own.fields.getValue("title").stamp + SyncTimestamp(a.now, 0, devB))
        val known = own.copy(fields = mapOf("title" to version))
        fun offer(seq: Long, changes: List<TagChange>) =
            SyncDocument("tags", TagChangeList.CHANGES_FORMAT, seq, TagChangeList.changesToMap(changes)).writeOwn(a.folder, devB, null, "test")
        offer(1, listOf(known))
        a.sync()
        assertEquals(emptyList<TagAck>(), a.acks())
        a.storage.saveField(1, "title", a.store.fieldState(1, "title").copy(stamp = version.stamp))
        a.start()
        a.sync()
        assertEquals(TagAckResult.APPLIED, a.acks()!!.single().fields.getValue("title").result)

        // Ist die Liste beschädigt, bleiben die Quittungen; die anderen Geräte laufen weiter.
        val path = File(root, "Strawberrytag-Sync/devices/$devB/tags.json")
        path.writeText("{")
        a.start()
        assertEquals(1, a.sync().errors.size)
        assertEquals(1, a.acks()!!.size)
        // Erst wenn der Eintrag aus einer lesbaren Liste verschwunden ist, entfallen sie.
        path.delete()
        offer(3, emptyList())
        a.sync()
        assertEquals(emptyList<TagAck>(), a.acks())
    }

    @Test fun copiedAppData() {
        val a = Phone(devA)
        a.write(mapOf("title" to "Two"))
        a.sync()
        a.write(mapOf("artist" to "Group"))
        a.absorb()
        a.clock.changeDeviceId(devC)
        a.state.forgetSeqs()
        a.module.deviceIdChanged(devC)
        a.sync()
        // Der Titel steht schon im Ordner des alten Geräts, nur der Interpret ist neu.
        assertEquals(setOf("title"), a.changes(devA)!!.single().fields.keys)
        val version = a.changes(devC)!!.single().fields
        assertEquals(setOf("artist"), version.keys)
        assertTrue(version.getValue("artist").stamp.time(devA) != null)
        // Was der alte Ordner anbietet, ist hier schon bekannt.
        assertEquals(TagAckResult.APPLIED, a.acks(devC)!!.single().fields.getValue("title").result)
    }

    @Test fun clockOfAnotherDevice() {
        val a = Phone(devA)
        val version = TagVersion(devB, values("Two"), listOf(values("One")), TagStamp(SyncTimestamp(a.now + 3 * day, 0, devB)))
        val change = TagChange(listOf("1".repeat(32)), SongRef.of(input("Two")), mapOf("title" to version))
        SyncDocument("tags", TagChangeList.CHANGES_FORMAT, 1, TagChangeList.changesToMap(listOf(change))).writeOwn(a.folder, devB, null, "test")
        assertTrue(a.sync().clockAhead)
        a.write(mapOf("title" to "Three"))
        a.absorb()
        assertTrue(a.own().single().fields.getValue("title").stamp.time(devA)!!.ms < a.now + day)
    }

    @Test fun limitedSize() {
        val phone = Phone(devA)
        phone.songs.update((1L..50L).map { SyncSongs.LocalSong(it, "Album/$it.mp3", SongRef.of(input("Song $it", "$it.mp3"))) })
        for (id in 1L..50L) phone.write(mapOf("title" to "New $id"), collectionId = id)
        phone.absorb()
        val all = phone.own()
        assertEquals(50, all.size)
        assertEquals(0, phone.store.waiting.value)
        val some = phone.store.ownChanges(5000)
        assertTrue(some.size in 1..49)
        assertEquals(50 - some.size, phone.store.waiting.value)
        // Die ältesten gehen vor.
        val times = all.map { it.fields.getValue("title").stamp.time(devA)!! }.sorted().take(some.size).toSet()
        assertEquals(times, some.map { it.fields.getValue("title").stamp.time(devA)!! }.toSet())
    }

    @Test fun storedForm() {
        val state = TagFieldState(values("a\nb", "\""), listOf(values(), values("x")), TagStamp(SyncTimestamp(5, 1, devA)), listOf(TagStamp(SyncTimestamp(6, 0, devB))), true)
        assertEquals(state, TagChangeJson.stateFromText(TagChangeJson.toText(state)))
        val info = TagChangeStorage.SongInfo(values(devA), values("meta:a"), values("a/b"), TagChange.Cover(true, SyncTimestamp(7, 0, devA)))
        assertEquals(info, TagChangeJson.infoFromText(TagChangeJson.toText(info)))
        assertFalse(TagChangeJson.toText(info.copy(cover = null)).contains("null"))
    }
}
