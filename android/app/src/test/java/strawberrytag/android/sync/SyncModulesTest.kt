package strawberrytag.android.sync

import java.io.File
import java.nio.file.Files
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.emptyFlow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.resume.ResumeStore
import strawberrytag.android.resume.WorkInput
import strawberrytag.android.resume.WorkKey

/** Gleiche Fälle wie `tests/src/syncsongs_test.cpp` am Desktop. */
class SyncModulesTest {
    private val devA = "a".repeat(32)
    private val devB = "b".repeat(32)
    private val format = "strawberrytag-sync-test"
    private val name = "test-0"

    internal class MemoryState : SyncState {
        val values = HashMap<String, String>()
        val files = HashMap<String, Pair<Long, String>>()
        val songs = LinkedHashMap<Long, SyncSongs.Entry>()
        override fun value(key: String) = values[key]
        override fun setValue(key: String, value: String) { values[key] = value }
        override fun reserveSeq(name: String, contentHash: String): Long {
            val (seq, hash) = files[name] ?: (0L to "")
            return if (hash == contentHash) seq else (seq + 1).also { files[name] = it to contentHash }
        }
        override fun forgetSeqs() = files.clear()
        override fun <T> transaction(block: () -> T) = block()
        override fun loadSongs() = songs.values.toList()
        override fun insertSong(entry: SyncSongs.Entry): Long = (songs.size + 1L).also { songs[it] = entry.copy(id = it) }
        override fun updateSong(entry: SyncSongs.Entry) { songs[entry.id] = entry }
    }

    private fun input(path: String, title: String, ms: Long = 182_000, artist: String = "Band", album: String = "Album") = WorkInput(
        title = title, album = album, albumArtist = "", artist = artist, genre = "", track = 1, disc = 0, durationMs = ms,
        fileName = path.substringAfterLast('/'), folder = path.substringBeforeLast('/'),
    )

    private fun song(id: Long, path: String, title: String, ms: Long = 182_000) = SyncSongs.LocalSong(id, path, SongRef.of(input(path, title, ms)))

    private fun key(title: String) = WorkKey.metaKey(input("a/b.mp3", title))

    private fun cases(): Map<String, Any?> {
        val file = listOf("../../tests/data/sync/song-refs.json", "../tests/data/sync/song-refs.json").map(::File).first { it.isFile }
        return SyncJson.parseObject(file.readText())!!
    }

    @Suppress("UNCHECKED_CAST")
    private fun Map<String, Any?>.list(field: String) = (getValue(field) as List<Map<String, Any?>>).also { assertTrue(it.isNotEmpty()) }

    @Test fun sharedCases() {
        val cases = cases()
        val index = SongRefIndex()
        for (song in cases.list("songs")) index.set(song["id"] as Long, SongRef.fromMap(song["song"] as Map<*, *>)!!)
        for (find in cases.list("finds")) {
            val case = find["case"] as String
            val result = index.find(SongRef.fromMap(find["song"] as Map<*, *>)!!)
            val text = when (result) {
                is SongRefIndex.Found -> "found"
                is SongRefIndex.Ambiguous -> "ambiguous"
                SongRefIndex.Missing -> "missing"
            }
            assertEquals(case, find["result"], text)
            assertEquals(case, find["id"], (result as? SongRefIndex.Found)?.id)
            assertEquals(case, find["candidates"], result.candidates)
        }
        for (end in cases["file_ends"] as List<*>) assertEquals((end as List<*>)[1], SongRef.fileEnd(end[0] as String))
        for (entry in cases.list("documents")) {
            val result = try {
                assertEquals(entry["seq"], SyncDocument.decode((entry["data"] as String).toByteArray(), devB, name, format, 1).seq)
                "success"
            } catch (e: SyncTooNewException) {
                "too_new"
            } catch (e: SyncException) {
                if (e.text == UiText.Res(R.string.sync_device_file_foreign)) "other_device" else "damaged"
            }
            assertEquals(entry["case"] as String, entry["result"], result)
        }
    }

    @Test fun references() {
        val ref = SongRef.of(input("Music/Album/01.mp3", "Lied").copy(musicbrainzTrackId = "1234"))
        assertEquals(listOf("mb:1234", key("Lied")), ref.keys)
        assertEquals(listOf("album/01.mp3"), ref.files)
        assertEquals(ref, SongRef.fromMap(SyncJson.parseObject(SyncJson.write(ref.toMap()))!!))

        val many = SongRef((0..8).map { "mb:$it" } + listOf("meta:a|b|1|1|neu|10", "meta:a|b|1|1|alt|10"))
        val written = SongRef.fromMap(many.toMap())!!
        assertEquals(8, written.keys.size)
        assertEquals("meta:a|b|1|1|neu|10", written.keys.last())

        assertNull(SongRef.fromMap(emptyMap<String, Any?>()))
        assertNull(SongRef.fromMap(mapOf("k" to listOf("mb:1"))))
        assertNull(SongRef.fromMap(mapOf("k" to listOf("meta:" + "x".repeat(SongRef.MAX_TEXT_LENGTH)))))
        assertNull(SongRef.fromMap(mapOf("k" to listOf(5L))))
        assertEquals(0L, SongRef.fromMap(mapOf("k" to listOf("meta:a|b|1|1|c|10"), "ms" to -5L))!!.lengthMs)
    }

    @Test fun remembersEarlierKeysAndFiles() {
        val state = MemoryState()
        val songs = SyncSongs(state)
        val id = songs.update(listOf(song(1, "Album/01.mp3", "One"))).single()
        assertTrue(songs.update(listOf(song(1, "Album/01.mp3", "One"))).isEmpty())
        // Nur die Tags geändert, das Umbenennen danach gescheitert oder später.
        assertEquals(setOf(id), songs.update(listOf(song(1, "Album/01.mp3", "Uno"))))
        assertEquals(setOf(id), songs.update(listOf(song(1, "Album/uno.mp3", "Uno"))))
        // Tags und Dateiname zugleich.
        assertEquals(setOf(id), songs.update(listOf(song(1, "Album/un.mp3", "Un"))))

        val loaded = SyncSongs(state)
        val entry = loaded.entry(id)!!
        assertEquals(listOf(key("Un"), key("Uno"), key("One")), entry.ref.keys)
        assertEquals(listOf("album/un.mp3", "album/uno.mp3", "album/01.mp3"), entry.ref.files)
        assertEquals(id, (loaded.find(SongRef.of(input("x/y.mp3", "One"))) as SongRefIndex.Found).id)
    }

    @Test fun keepsMissingSongs() {
        val songs = SyncSongs(MemoryState())
        val id = songs.update(listOf(song(1, "Album/01.mp3", "One"))).single()
        assertTrue(songs.update(emptyList()).isEmpty())
        assertFalse(songs.entry(id)!!.isPresent)
        assertEquals(SongRefIndex.Missing, songs.find(SongRef.of(input("Album/01.mp3", "One"))))
        // An anderer Stelle wieder da, mit anderer ID.
        assertEquals(setOf(id), songs.update(listOf(song(7, "Andere/x.mp3", "One"))))
        assertEquals(id, songs.idOf(7))
        // Ersetzt durch einen anderen Titel mit demselben Dateinamen.
        val other = songs.update(listOf(song(7, "Andere/x.mp3", "Other", 300_000))).single()
        assertNotEquals(id, other)
        assertFalse(songs.entry(id)!!.isPresent)
    }

    @Test fun survivesRebuiltMediaStore() {
        val songs = SyncSongs(MemoryState())
        songs.update(listOf(song(1, "Album/01.mp3", "One"), song(2, "Album/02.mp3", "Two")))
        val one = songs.idOf(1)!!
        val two = songs.idOf(2)!!
        // IDs vertauscht, dazu ein neuer Titel gleicher Länge mit einer alten ID.
        songs.update(listOf(song(1, "Album/00.mp3", "Zero"), song(2, "Album/01.mp3", "One"), song(3, "Album/02.mp3", "Two")))
        assertEquals(one, songs.idOf(2))
        assertEquals(two, songs.idOf(3))
        assertEquals(3, songs.ids().size)
        assertEquals(listOf(key("One")), songs.entry(one)!!.ref.keys)
    }

    @Test fun largeCollection() {
        val state = MemoryState()
        val all = (1L..50_000L).map { SyncSongs.LocalSong(it, "a${it / 100}/$it.mp3", SongRef.of(input("a${it / 100}/$it.mp3", "Title $it", 180_000 + it, "Artist ${it / 100}"))) }
        val songs = SyncSongs(state)
        assertEquals(all.size, songs.update(all).size)
        assertTrue(songs.update(all).isEmpty())
        assertTrue(all.all { songs.find(it.ref) is SongRefIndex.Found })
    }

    private fun tempFolder(passphrase: String?): Triple<SyncFolder, FileSyncDir, ByteArray?> {
        val dir = FileSyncDir(Files.createTempDirectory("quavel-sync").toFile().also { it.deleteOnExit() })
        val folder = SyncFolder(dir)
        return Triple(folder, dir, folder.create(passphrase, scryptLogN = 10))
    }

    private fun document(seq: Long, value: String, version: Long = 1) =
        SyncDocument(name, format, seq, mapOf("records" to listOf(value), "n" to 1.0), version, version)

    @Test fun documents() {
        for (passphrase in listOf(null, "passphrase")) {
            val (folder, dir, identity) = tempFolder(passphrase)
            fun write(device: String, document: SyncDocument) = document.writeOwn(folder, device, identity, "test")
            assertEquals(SyncDocument.WriteResult.WRITTEN, write(devB, document(1, "a")))
            assertEquals(SyncDocument.WriteResult.UNCHANGED, write(devB, document(1, "a")))
            assertEquals(SyncDocument.WriteResult.UNCHANGED, write(devB, document(2, "a")))
            assertEquals(SyncDocument.WriteResult.WRITTEN, write(devB, document(5, "original")))
            // Kopierte App-Daten wissen weniger oder haben seit der Kopie selbst etwas geändert.
            assertEquals(SyncDocument.WriteResult.COPIED, write(devB, document(4, "copy")))
            assertEquals(SyncDocument.WriteResult.COPIED, write(devB, document(5, "copy")))

            val stamps = HashMap<String, SyncDir.Entry>()
            fun read() = SyncDocument.readOthers(folder, devA, identity, listOf(name, "test-1"), format, 1, stamps)
            val file = read().single()
            assertEquals(devB, file.deviceId)
            assertEquals(5L, file.document!!.seq)
            assertEquals(listOf("original"), file.document.content["records"])
            assertTrue(read().isEmpty())

            // Zu neu: jedes Mal gemeldet, auch vom eigenen Gerät nicht ersetzt. Der Rest läuft weiter.
            write(devB, document(6, "newer version", version = 2))
            repeat(2) { assertEquals(UiText.Res(R.string.sync_device_file_too_new), read().single().error) }
            try {
                write(devB, document(7, "older version"))
                fail()
            } catch (e: SyncTooNewException) {
            }

            // Beschädigt: gemeldet, vom eigenen Gerät neu geschrieben.
            val path = "${SyncFolder.ROOT}/devices/$devB/$name.json" + if (passphrase != null) ".age" else ""
            dir.write(path, "kaputt".toByteArray())
            assertNotNull(read().single().error)
            assertEquals(SyncDocument.WriteResult.WRITTEN, write(devB, document(8, "b")))
            // Die Hörpositionen stören sich nicht daran.
            assertTrue(folder.readOtherDevices(devA, identity).isEmpty())
        }
    }

    @Test fun fileNames() {
        for (valid in listOf("titles-0", "tags-ack", "playlists")) assertTrue(valid, SyncFolder.isValidFileName(valid))
        for (invalid in listOf("", "../x", "a/b", "a.b", "-a", "A", "a\n", "a".repeat(65))) assertFalse(invalid, SyncFolder.isValidFileName(invalid))
    }

    private inner class FakeModule : SyncModule {
        override var enabled = true
        override val usesSongs = true
        override val changed: Flow<Long> = emptyFlow()
        var value = "first"
        var runs = 0
        override fun attach(clock: SyncClock) = Unit
        override fun deviceIdChanged(deviceId: String) = Unit
        override fun run(folder: SyncFolder, context: SyncModule.Context, library: SyncModule.Library?): SyncModule.Result {
            runs++
            val content = mapOf("value" to value)
            val seq = library!!.state.reserveSeq(name, SyncDocument.contentHash(content))
            val result = SyncDocument(name, format, seq, content).writeOwn(folder, context.deviceId, context.identity, context.app)
            return SyncModule.Result(profileCopied = result == SyncDocument.WriteResult.COPIED)
        }
    }

    @Test fun modules() {
        val (folder, _, _) = tempFolder(null)
        val store = ResumeStore(deviceId = devA)
        val clock = SyncClock(devA)
        val fake = FakeModule()
        val modules = listOf(ResumeSyncModule(store), fake)
        modules.forEach { it.attach(clock) }
        val state = MemoryState()
        val library = SyncModule.Library(state, SyncSongs(state))
        fun run(library: SyncModule.Library?) = SyncRun.runModules(modules, folder, SyncModule.Context(clock.deviceId, null, "test"), library)

        // Ohne eingelesene Bibliothek nur die Hörpositionen.
        run(null)
        assertEquals(setOf("resume"), folder.deviceFiles(devA).keys)
        assertEquals(0, fake.runs)
        assertFalse(run(library).profileCopied)
        assertEquals(setOf("resume", name), folder.deviceFiles(devA).keys)

        // Das Original schreibt weiter, dies ist die Kopie.
        SyncDocument(name, format, 50, mapOf("value" to "original")).writeOwn(folder, devA, null, "test")
        fake.value = "copy"
        assertTrue(run(library).profileCopied)
        clock.changeDeviceId(devB)
        state.forgetSeqs()
        modules.forEach { it.deviceIdChanged(devB) }
        assertFalse(run(library).profileCopied)
        assertEquals(devB, store.deviceId)
        assertEquals(devB, clock.now().device)
        assertEquals(setOf("resume", name), folder.deviceFiles(devB).keys)
        assertEquals(50L, SyncDocument.decode(folder.readDeviceFile(devA, name, null)!!, devA, name, format, 1).seq)

        fake.enabled = false
        val runs = fake.runs
        run(library)
        assertEquals(runs, fake.runs)
    }
}
