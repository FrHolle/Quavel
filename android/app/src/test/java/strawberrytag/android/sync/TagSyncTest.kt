package strawberrytag.android.sync

import java.io.File
import java.nio.file.Files
import java.io.IOException
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.runBlocking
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
        val folder = SyncFolder(UntimedSyncDir(FileSyncDir(root))).also { if (!it.exists()) it.create(null) else it.open() }
        /** Die Musikdatei. */
        var tags = mapOf("title" to listOf("One"), "artist" to listOf("Band"), "genre" to listOf("Rock", "Pop"), "track" to listOf("1/9"), "year" to emptyList(), "lyrics" to emptyList())
        var file = "01"
        lateinit var store: TagChangeStore
        lateinit var module: TagSyncModule
        lateinit var proposer: TagProposer
        lateinit var applier: TagApplier
        /** Die Datei lässt sich nicht schreiben. */
        var readOnly = false

        init {
            scan()
            start()
        }

        fun scan() = songs.update(listOf(SyncSongs.LocalSong(7, "Album/$file.mp3", SongRef.of(input(tags.getValue("title").firstOrNull().orEmpty(), "$file.mp3")))))

        fun start() {
            store = TagChangeStore(state, storage, songs, clock)
            module = TagSyncModule(MutableStateFlow(store), { true }, { it.absorb(journal) { TagSyncFields.of(tags, file) } })
            module.attach(clock)
            proposer = TagProposer(store, songs) { TagSyncFields.of(tags, file) }
            applier = TagApplier(store, { TagSyncFields.of(tags, file) }) { _, fields, check ->
                if (readOnly) throw IOException("test")
                check.before(TagSyncFields.of(tags, null))
                val after = tags + fields.filterKeys { it != "filename" }
                check.after(TagSyncFields.of(after, null))
                tags = after
                fields["filename"]?.let { file = it.single() }
            }
        }

        fun proposals(): List<TagProposal> { absorb(); return proposer.build(module.remote.value) }
        fun field(name: String) = proposals().single().let { proposal -> proposal to proposal.fields.single { it.name == name } }
        /** Entscheidet für ein Feld; null für „hier nicht“. */
        fun choose(name: String, value: List<String>?): TagApplier.Result {
            now += 1000
            val (proposal, field) = this@Phone.field(name)
            return runBlocking { applier.apply(listOf(TagChoice(proposal, field, value))) }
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

    private fun offer(phone: Phone, seq: Long, vararg fields: Pair<String, TagVersion>, song: SongRef = SongRef.of(input("One")), cover: TagChange.Cover? = null) {
        val change = TagChange(listOf("1".repeat(32)), song, mapOf(*fields), cover = cover)
        SyncDocument("tags", TagChangeList.CHANGES_FORMAT, seq, TagChangeList.changesToMap(listOf(change))).writeOwn(phone.folder, devB, null, "test")
    }

    private fun version(value: List<String>, old: List<String>, ms: Long) = TagVersion(devB, value, listOf(old), TagStamp(SyncTimestamp(ms, 0, devB)))

    @Test fun takesOverAndUndoes() {
        val a = Phone(devA)
        val b = Phone(devB)
        a.write(mapOf("title" to "Two"), name = "02")
        a.sync()
        b.sync()
        val proposal = b.proposals().single()
        assertEquals(TagProposal.Match.CERTAIN, proposal.match)
        assertEquals(listOf("filename", "title"), proposal.fields.map { it.name })
        assertTrue(proposal.fields.all { it.preselected && it.decision.result == TagDecision.Result.SUCCESSOR })
        // Bis zur Entscheidung bleibt die Datei, wie sie ist.
        assertEquals(values("One"), b.tags["title"])

        val result = runBlocking { b.applier.apply(proposal.fields.map { TagChoice(proposal, it, it.decision.value) }) }
        assertEquals(emptyMap<Long, Any>(), result.errors)
        assertEquals(setOf(7L), result.written)
        assertEquals(values("Two"), b.tags["title"])
        assertEquals("02", b.file)
        b.scan()
        assertEquals(emptyList<TagProposal>(), b.proposals())
        // Es ist keine Änderung dieses Geräts.
        assertEquals(emptyList<TagChange>(), b.own())
        b.sync()
        assertEquals(setOf(TagAckResult.APPLIED), b.acks()!!.single().fields.values.map { it.result }.toSet())

        b.now += 1000
        assertEquals(emptyMap<Long, Any>(), runBlocking { b.applier.undo(result.undo) }.errors)
        assertEquals(values("One"), b.tags["title"])
        assertEquals("01", b.file)
        b.scan()
        // Wieder offen, auch wenn das andere Gerät es nicht mehr anbietet und nach einem Neustart.
        b.start()
        assertEquals(listOf("filename", "title"), b.proposals().single().fields.map { it.name })
        assertEquals(emptyList<TagChange>(), b.own())
    }

    @Test fun conflictIsDecidedForAllDevices() {
        val a = Phone(devA)
        val b = Phone(devB)
        a.write(mapOf("title" to "Two"))
        b.write(mapOf("title" to "Three"))
        a.sync()
        b.sync()
        val field = b.field("title").second
        assertEquals(TagDecision.Result.CONFLICT, field.decision.result)
        assertEquals(TagDecision.Reason.INDEPENDENT, field.decision.reason)
        assertFalse(field.preselected)
        // Der Wert von hier: Die Datei bleibt, die anderen Geräte erfahren die Entscheidung.
        val result = b.choose("title", values("Three"))
        assertEquals(emptySet<Long>(), result.written)
        assertEquals(emptyList<TagProposal>(), b.proposals())
        b.sync()
        a.sync()
        val there = a.field("title").second
        assertEquals(TagDecision.Result.SUCCESSOR, there.decision.result)
        assertEquals(setOf(7L), a.choose("title", there.decision.value).written)
        assertEquals(values("Three"), a.tags["title"])
        a.sync()
        b.sync()
        assertEquals(emptyList<TagProposal>(), a.proposals() + b.proposals())
    }

    @Test fun declinedOnlyHere() {
        val a = Phone(devA)
        val b = Phone(devB)
        a.write(mapOf("genre" to "Pop"))
        a.sync()
        b.sync()
        b.choose("genre", null)
        assertEquals(values("Rock", "Pop"), b.tags["genre"])
        assertEquals(emptyList<TagProposal>(), b.proposals())
        b.sync()
        assertEquals(TagAckResult.DECLINED, b.acks()!!.single().fields.getValue("genre").result)
        // Eine spätere Änderung wird wieder angeboten.
        a.write(mapOf("genre" to "Jazz"))
        a.sync()
        b.sync()
        assertEquals(values("Jazz"), b.field("genre").second.decision.value)
    }

    @Test fun neverOverwritesWhatWasNotShown() {
        val a = Phone(devA)
        offer(a, 1, "title" to version(values("Two"), values("One"), a.now))
        a.sync()
        val (proposal, field) = a.field("title")
        a.tags += "title" to values("Other")
        val choice = listOf(TagChoice(proposal, field, field.decision.value))
        assertEquals(setOf(7L), runBlocking { a.applier.apply(choice) }.errors.keys)
        assertEquals(values("Other"), a.tags["title"])
        a.tags += "title" to values("One")
        a.readOnly = true
        val failed = runBlocking { a.applier.apply(choice) }
        assertEquals(setOf(7L), failed.errors.keys)
        assertEquals(emptyList<Any>(), failed.undo)
        // Nicht geschrieben heißt weiter offen.
        assertEquals("title", a.field("title").second.name)
    }

    @Test fun whatCannotBeWritten() {
        val a = Phone(devA)
        val synced = "[00:01.00]Line"
        a.tags += "lyrics" to values("Text")
        offer(
            a, 1, "filename" to version(values("a:b"), values("01"), a.now), "composer" to version(values("Bach"), values(), a.now),
            "synced_lyrics" to version(values(synced), values(), a.now),
            cover = TagChange.Cover(false, SyncTimestamp(a.now, 0, devB)),
        )
        a.sync()
        val proposal = a.proposals().single()
        val fields = proposal.fields.associateBy { it.name }
        assertFalse(fields.getValue("filename").writable)
        // Diese Datei kennt das Feld nicht.
        assertFalse(fields.getValue("composer").writable)
        assertTrue(fields.getValue("synced_lyrics").writable)
        assertFalse(fields.getValue("synced_lyrics").preselected)
        assertEquals(setOf(7L), a.choose("synced_lyrics", values(synced)).written)
        assertEquals(values(synced), a.tags["lyrics"])

        assertTrue(a.proposals().single().cover != null)
        a.store.coverSeen(proposal.id!!, proposal.changes)
        assertNull(a.proposals().single().cover)
    }

    @Test fun uncertainSongs() {
        val a = Phone(devA)
        a.songs.update(listOf(8L, 9L).map { SyncSongs.LocalSong(it, "Other/$it.mp3", SongRef.of(input("One", "$it.mp3"))) })
        offer(a, 1, "title" to version(values("Two"), values("One"), a.now), song = SongRef.of(input("One", "99.mp3")))
        a.sync()
        val proposal = a.proposals().single()
        assertEquals(TagProposal.Match.UNCERTAIN, proposal.match)
        assertEquals(2, proposal.candidates.size)
        a.proposer.choose(proposal.changes.single(), proposal.candidates.last())
        assertEquals(proposal.candidates.last(), a.proposals().single().id)

        offer(a, 2, "title" to version(values("Two"), values("Else"), a.now), song = SongRef.of(input("Else")))
        a.start()
        a.sync()
        assertEquals(TagProposal.Match.MISSING, a.proposals().single().match)
        assertFalse(a.proposals().single().isOpen)
    }

    @Test fun swappedTitles() {
        val a = Phone(devA)
        // Der Titel 9 heißt schon so wie der Titel 8 auf dem anderen Gerät jetzt.
        a.songs.update(listOf(8L to "Eins", 9L to "Zwei").map { (id, title) -> SyncSongs.LocalSong(id, "Other/$id.mp3", SongRef.of(input(title, "$id.mp3"))) })
        val song = SongRef.of(input("Zwei", "99.mp3")).let { it.copy(keys = it.keys + SongRef.of(input("Eins", "99.mp3")).keys) }
        offer(a, 1, "title" to version(values("Zwei"), values("Eins"), a.now), song = song)
        a.sync()
        val proposer = TagProposer(a.store, a.songs) { id -> mapOf("title" to values(if (id == 8L) "Eins" else "Zwei")) }
        val proposal = proposer.build(a.module.remote.value).single()
        assertEquals(TagProposal.Match.CERTAIN, proposal.match)
        assertEquals(8L, a.songs.entry(proposal.id!!)?.collectionId)
    }

    @Test fun shownValues() {
        assertEquals("a; b c", TagValueText.of("artist", values("a", "b\nc")))
        assertEquals("x<U+202E>y", TagValueText.of("title", values("x\u202Ey")))
        assertEquals("3 (CD 2)", TagValueText.of("position", values("3", "2")))
        assertEquals("", TagValueText.of("title", values()))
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
        val info = TagChangeStorage.SongInfo(values(devA), values("meta:a"), values("a/b"), TagChange.Cover(true, SyncTimestamp(7, 0, devA)),
            TagStamp(SyncTimestamp(8, 0, devB)), mapOf("title" to listOf(TagVersion(devB, values("x"), listOf(values("y"), values()), TagStamp(SyncTimestamp(9, 0, devB))))))
        assertEquals(info, TagChangeJson.infoFromText(TagChangeJson.toText(info)))
        assertFalse(TagChangeJson.toText(info.copy(cover = null)).contains("null"))
    }
}
