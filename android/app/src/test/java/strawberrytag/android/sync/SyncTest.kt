package strawberrytag.android.sync

import java.io.File
import java.nio.file.Files
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.resume.ResumeRecord
import strawberrytag.android.resume.ResumeStore

/**
 * Gleiche Fälle wie `tests/src/sync_test.cpp` am Desktop. Die age-Testdaten stammen aus einer unabhängigen
 * Umsetzung (Python, Paket cryptography): `tests/data/sync/age-vectors.txt` im Strawberrytag-Repository.
 */
class SyncTest {
    private val devA = "a".repeat(32)
    private val devB = "b".repeat(32)

    private fun hex(s: String) = ByteArray(s.length / 2) { s.substring(2 * it, 2 * it + 2).toInt(16).toByte() }

    private fun pattern(size: Int) = ByteArray(size) { ((it * 7) and 0xff).toByte() }

    private fun vectors(): Map<String, List<String>> {
        val file = listOf("../../tests/data/sync/age-vectors.txt", "../tests/data/sync/age-vectors.txt").map(::File).first { it.isFile }
        return file.readLines().map { it.split(' ') }.filter { it.size >= 2 }
            .associate { p -> (if (p.size == 3) p[0] + " " + p[1] else p[0]) to listOf(p.last()) }
    }

    private fun tempDir(): File = Files.createTempDirectory("strawberrytag-sync").toFile().also { it.deleteOnExit() }

    // Uhr

    @Test fun timestamps() {
        val t = SyncTimestamp.parse("1765540800000-0003-$devA")!!
        assertEquals(1765540800000L, t.ms)
        assertEquals(3L, t.counter)
        assertEquals("1765540800000-0003-$devA", t.toString())
        assertNotNull(SyncTimestamp.parse("1765540800000-123456789-$devA"))
        assertNull(SyncTimestamp.parse("1765540800000-003-$devA"))
        assertNull(SyncTimestamp.parse("1765540800000-0003-local"))
        assertNull(SyncTimestamp.parse("1765540800000-0003-${devA.uppercase()}"))
        assertNull(SyncTimestamp.parse(""))
        // Zähler numerisch, nicht als Text vergleichen; gleiche Reihenfolge wie im Lesezeichen-Speicher.
        val a = "1765540800000-9999-$devB"
        val b = "1765540800000-10000-$devA"
        assertTrue(SyncTimestamp.parse(a)!! < SyncTimestamp.parse(b)!!)
        assertTrue(ResumeRecord.compareClock(a, b) < 0)
        assertTrue(SyncTimestamp.parse("1765540800000-0001-$devA")!! < SyncTimestamp.parse("1765540800000-0001-$devB")!!)
    }

    @Test fun clock() {
        var wall = 1_000_000_000_000L
        val clock = SyncClock(devA) { wall }
        val t1 = clock.now()
        val t2 = clock.now()
        assertTrue(t2 > t1)
        wall -= 5000 // Uhr läuft rückwärts
        assertTrue(clock.now() > t2)
        wall += 10_000
        assertTrue(clock.observe(SyncTimestamp(wall + 60_000, 7, devB)))
        val t3 = clock.now()
        assertEquals(wall + 60_000, t3.ms)
        assertEquals(8L, t3.counter)
        // Mehr als 24 Stunden voraus: nicht übernehmen.
        assertFalse(clock.observe(SyncTimestamp(wall + SyncClock.MAX_DRIFT_MS + 120_000, 0, devB)))
        assertEquals(wall + 60_000, clock.now().ms)
        assertTrue(SyncClock.isValidDeviceId(ResumeStore.newDeviceId()))
        assertFalse(SyncClock.isValidDeviceId("x".repeat(32)))
    }

    // Krypto-Bausteine

    @Test fun x25519Rfc7748() {
        val alice = hex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a")
        val bob = hex("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb")
        assertArrayEquals(hex("8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a"), X25519.publicKey(alice))
        assertArrayEquals(hex("de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f"), X25519.publicKey(bob))
        val shared = hex("4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742")
        assertArrayEquals(shared, X25519.sharedSecret(alice, X25519.publicKey(bob)))
        assertArrayEquals(shared, X25519.sharedSecret(bob, X25519.publicKey(alice)))
        // Punkt kleiner Ordnung
        assertNull(X25519.sharedSecret(alice, ByteArray(32)))
    }

    @Test fun scryptRfc7914() {
        assertArrayEquals(
            hex("77d6576238657b203b19ca42c18a0497f16b4844e3074ae8dfdffa3fede21442fcd0069ded0948f8326a753a0fc81f17e8d3e0fb2e0d3628cf35e20c38d18906"),
            Scrypt.derive(ByteArray(0), ByteArray(0), logN = 4, r = 1, p = 1, length = 64),
        )
        assertArrayEquals(
            hex("fdbabe1c9d3472007856e7190d01e9fe7c6ad7cbc8237830e77376634b3731622eaf30d92e22a3886ff109279d9830dac727afb94a83ee6d8360cbdfa2cc0640"),
            Scrypt.derive("password".toByteArray(), "NaCl".toByteArray(), logN = 10, r = 8, p = 16, length = 64),
        )
    }

    @Test fun bech32AndKeys() {
        val v = vectors()
        val identity = ByteArray(32) { (it + 1).toByte() }
        assertEquals(v.getValue("IDENTITY")[0], Age.encodeIdentity(identity))
        assertArrayEquals(identity, Age.decodeIdentity(v.getValue("IDENTITY")[0]))
        assertArrayEquals(identity, Age.decodeIdentity(v.getValue("IDENTITY")[0].lowercase()))
        assertEquals(v.getValue("RECIPIENT")[0], Age.encodeRecipient(Age.recipientOf(identity)))
        assertArrayEquals(Age.recipientOf(identity), Age.decodeRecipient(v.getValue("RECIPIENT")[0]))
        // Falsche Prüfsumme, falscher Präfix
        val broken = v.getValue("RECIPIENT")[0].dropLast(1) + "q"
        assertNull(Age.decodeRecipient(broken))
        assertNull(Age.decodeIdentity(v.getValue("RECIPIENT")[0]))
        assertNull(Age.decodeRecipient(v.getValue("RECIPIENT")[0].replaceFirst("age1q", "age1Q")))
    }

    // age

    @Test fun decryptsIndependentVectors() {
        val v = vectors()
        val identity = Age.decodeIdentity(v.getValue("IDENTITY")[0])!!
        for (size in listOf(0, 5, 1000)) {
            val data = java.util.Base64.getDecoder().decode(v.getValue("X25519 $size")[0])
            assertArrayEquals("Größe $size", pattern(size), Age.decryptWithIdentity(data, identity))
        }
        val scrypt = java.util.Base64.getDecoder().decode(v.getValue("SCRYPT")[0])
        assertEquals("Strawberrytag", String(Age.decryptWithPassphrase(scrypt, "correct horse battery")))
        try {
            Age.decryptWithPassphrase(scrypt, "wrong")
            fail()
        } catch (e: SyncException) {
            assertEquals(UiText.Res(R.string.age_wrong_passphrase), e.text)
        }
    }

    @Test fun roundTripsAllChunkSizes() {
        val identity = Age.newIdentity()
        val recipient = Age.recipientOf(identity)
        for (size in listOf(0, 1, 65535, 65536, 65537, 200000)) {
            val ciphertext = Age.encryptToRecipient(pattern(size), recipient)
            assertTrue(Age.isAgeFile(ciphertext))
            assertArrayEquals("Größe $size", pattern(size), Age.decryptWithIdentity(ciphertext, identity))
        }
        val withPassphrase = Age.encryptWithPassphrase(pattern(70000), "correct horse battery", 10)
        assertArrayEquals(pattern(70000), Age.decryptWithPassphrase(withPassphrase, "correct horse battery"))

        // Für die Gegenprüfung mit der Python-Umsetzung oder dem Werkzeug age, siehe docs/sync-format-v1.md.
        System.getenv("STRAWBERRYTAG_SYNC_AGE_DUMP")?.let { dir ->
            File(dir, "android-identity.txt").writeText(Age.encodeIdentity(identity))
            File(dir, "android-x25519.age").writeBytes(Age.encryptToRecipient(pattern(200000), recipient))
            File(dir, "android-scrypt.age").writeBytes(withPassphrase)
        }
    }

    @Test fun rejectsTamperingWrongKeyAndTruncation() {
        val identity = Age.newIdentity()
        val ciphertext = Age.encryptToRecipient(pattern(100000), Age.recipientOf(identity))
        fun rejects(data: ByteArray, key: ByteArray = identity) {
            try {
                Age.decryptWithIdentity(data, key)
                fail("nicht abgelehnt")
            } catch (e: SyncException) {
            }
        }
        rejects(ciphertext, Age.newIdentity())
        for (position in listOf(30, 120, ciphertext.size / 2, ciphertext.size - 1)) {
            rejects(ciphertext.copyOf().also { it[position] = (it[position].toInt() xor 1).toByte() })
        }
        rejects(ciphertext.copyOf(ciphertext.size - 16))
        // Abgeschnitten genau an der Blockgrenze: der letzte Block fehlt, der vorige ist nicht als letzter markiert.
        val headerEnd = String(ciphertext, Charsets.ISO_8859_1).indexOf("\n", String(ciphertext, Charsets.ISO_8859_1).indexOf("--- ")) + 1
        rejects(ciphertext.copyOf(headerEnd + 16 + 65536 + 16))
        rejects(ciphertext + byteArrayOf(0))
    }

    // Ordner

    private fun record(work: String, posMs: Long, t: SyncTimestamp, extra: Map<String, Any?> = emptyMap()) = ResumeRecord(
        work = work, kind = ResumeRecord.KIND_AUDIOBOOK, track = "meta:a|b|1|1|c|100", posMs = posMs, trackDurMs = 600000, t = t.toString(), extra = extra,
    )

    @Test fun unencryptedFolder() {
        val root = tempDir()
        val folder = SyncFolder(FileSyncDir(root))
        assertFalse(folder.exists())
        assertNull(folder.create(null))
        assertTrue(folder.exists())
        val opened = SyncFolder(FileSyncDir(root)).apply { open() }
        assertFalse(opened.encrypted)

        val now = System.currentTimeMillis()
        val records = listOf(
            record("work:b", 1000, SyncTimestamp(now, 0, devA), mapOf("future_field" to listOf(1L, "x"), "n" to SyncJson.JSON_NULL)),
            record("work:a", 2000, SyncTimestamp(now, 1, devA)),
            record("work:c", 3000, SyncTimestamp(now, 2, devB)), // vom anderen Gerät, wird nicht geschrieben
        )
        assertTrue(opened.writeOwnDevice(devA, records, null, "test"))
        assertFalse(opened.writeOwnDevice(devA, records, null, "test"))
        val file = File(root, "Strawberrytag-Sync/devices/$devA/resume.json")
        assertTrue(file.isFile)
        val back = opened.readDevice(devA, null)
        assertEquals(listOf("work:a", "work:b"), back.map { it.work })
        assertEquals(listOf(1L, "x"), back[1].extra["future_field"])
        assertTrue(file.readText().contains("\"n\":null"))

        // Gerätedatei, die angeblich zu einem anderen Gerät gehört
        File(root, "Strawberrytag-Sync/devices/$devB").mkdirs()
        file.copyTo(File(root, "Strawberrytag-Sync/devices/$devB/resume.json"))
        File(root, "Strawberrytag-Sync/devices/$devB (Konflikt)").mkdirs()
        val others = opened.readOtherDevices("c".repeat(32), null)
        assertEquals(listOf(devA, devB), others.map { it.deviceId })
        assertEquals(UiText.Res(R.string.sync_device_file_foreign), others[1].error)
    }

    @Test fun positionsAreLimited() {
        val large = SyncFolder.recordFromMap(mapOf("pos_ms" to Long.MAX_VALUE, "track_dur_ms" to Long.MAX_VALUE))
        assertEquals(ResumeRecord.MAX_POSITION_MS, large.posMs)
        assertEquals(ResumeRecord.MAX_POSITION_MS, large.trackDurMs)
        val negative = SyncFolder.recordFromMap(mapOf("pos_ms" to Long.MIN_VALUE, "track_dur_ms" to -1))
        assertEquals(0L, negative.posMs)
        assertEquals(0L, negative.trackDurMs)
    }

    @Test fun readsDesktopFiles() {
        // So schreibt Qt die Datei am Desktop: Zahlen ohne Nachkommastellen, Felder alphabetisch.
        val json = """{"app":"strawberrytag-desktop/1.2.31-tag4.6.0","device":"$devB","format":"strawberrytag-sync-resume","records":[""" +
            """{"kind":"audiobook","pinned":false,"pos_ms":61000,"speed":1,"state":"in_progress","t":"1765540800000-0000-$devB","track":"mb:x","track_dur_ms":1800000,"work":"mbalbum:y"},""" +
            """{"kind":"podcast","pinned":true,"pos_ms":5,"speed":1.25,"state":"in_progress","t":"1765540800000-0001-$devA","track":"t","track_dur_ms":0,"work":"pod:z"}""" +
            """],"version":1}"""
        val records = SyncFolder.decodeRecords(json.toByteArray(), devB)
        assertEquals(1, records.size)
        assertEquals(61000L, records[0].posMs)
        assertEquals(1.0, records[0].speed, 0.0)
        assertTrue(records[0].extra.isEmpty())
        val fast = json.replace("\"speed\":1,", "\"speed\":100,")
        assertEquals(4.0, SyncFolder.decodeRecords(fast.toByteArray(), devB)[0].speed, 0.0)
    }

    @Test fun encryptedFolder() {
        val root = tempDir()
        val identity = SyncFolder(FileSyncDir(root)).create("correct horse battery staple", scryptLogN = 10)!!
        val joined = SyncFolder(FileSyncDir(root)).apply { open() }
        assertTrue(joined.encrypted)
        try {
            joined.unlock("falsche Passphrase")
            fail()
        } catch (e: SyncException) {
            assertEquals(UiText.Res(R.string.age_wrong_passphrase), e.text)
        }
        val unlocked = joined.unlock("correct horse battery staple")
        assertArrayEquals(identity, unlocked)
        assertTrue(joined.isKeyOfFolder(unlocked))
        assertFalse(joined.isKeyOfFolder(Age.newIdentity()))

        val now = System.currentTimeMillis()
        assertTrue(joined.writeOwnDevice(devA, listOf(record("work:a", 1000, SyncTimestamp(now, 0, devA))), unlocked, "test"))
        val file = File(root, "Strawberrytag-Sync/devices/$devA/resume.json.age")
        assertTrue(Age.isAgeFile(file.readBytes()))
        assertFalse(String(file.readBytes(), Charsets.ISO_8859_1).contains("work:a"))
        assertFalse(joined.writeOwnDevice(devA, listOf(record("work:a", 1000, SyncTimestamp(now, 0, devA))), unlocked, "test"))
        assertEquals(1000L, joined.readDevice(devA, unlocked).single().posMs)
        // Die Schlüsseldatei ist eine age-Identitätsdatei.
        val keyText = String(Age.decryptWithPassphrase(File(root, "Strawberrytag-Sync/keys/group.key.age").readBytes(), "correct horse battery staple"))
        assertTrue(keyText.startsWith("# Strawberrytag sync key\nAGE-SECRET-KEY-1"))
        System.getenv("STRAWBERRYTAG_SYNC_AGE_DUMP")?.let { root.copyRecursively(File(it, "android-folder"), overwrite = true) }
    }

    @Test fun refusesTurnedOffEncryption() {
        val root = tempDir()
        val identity = SyncFolder(FileSyncDir(root)).create("correct horse battery staple", scryptLogN = 10)!!
        SyncFolder(FileSyncDir(root)).apply { open() }.checkEncryptionKept(identity)
        // Jemand stellt das Manifest im geteilten Ordner auf unverschlüsselt um.
        val manifest = File(root, "Strawberrytag-Sync/manifest.json")
        manifest.writeText(manifest.readText().replace("\"age\"", "\"none\""))
        val changed = SyncFolder(FileSyncDir(root)).apply { open() }
        assertFalse(changed.encrypted)
        try {
            changed.checkEncryptionKept(identity)
            fail()
        } catch (e: SyncException) {
            assertEquals(UiText.Res(R.string.sync_encryption_removed), e.text)
        }
        // Ein Gerät, das nie einen Schlüssel hatte, gleicht weiter ab.
        changed.checkEncryptionKept(null)
    }

    /** Wer die Dateien im Ordner ändern kann, aber keinen Schlüssel hat, setzt einen anderen öffentlichen Schlüssel ins Manifest. */
    @Test fun refusesSwappedPublicKey() {
        val root = tempDir()
        val folder = SyncFolder(FileSyncDir(root))
        val identity = folder.create("correct horse battery staple", scryptLogN = 10)!!
        val now = System.currentTimeMillis()
        assertTrue(folder.writeOwnDevice(devA, listOf(record("work:a", 1000, SyncTimestamp(now, 0, devA))), identity, "test"))
        val deviceFile = File(root, "Strawberrytag-Sync/devices/$devA/resume.json.age")
        val before = deviceFile.readBytes()

        val other = Age.newIdentity()
        val manifest = File(root, "Strawberrytag-Sync/manifest.json")
        manifest.writeText(manifest.readText().replace(Age.encodeRecipient(folder.recipient!!), Age.encodeRecipient(Age.recipientOf(other))))

        val swapped = SyncFolder(FileSyncDir(root)).apply { open() }
        assertFalse(swapped.isKeyOfFolder(identity))
        // Auch ohne die Prüfung in AppSync verschlüsselt das Gerät nicht für den anderen Schlüssel, seine Datei bleibt, wie sie war.
        try {
            swapped.writeOwnDevice(devA, listOf(record("work:b", 2000, SyncTimestamp(now, 1, devA))), identity, "test")
            fail()
        } catch (e: SyncException) {
            assertEquals(UiText.Res(R.string.sync_wrong_device_key), e.text)
        }
        assertArrayEquals(before, deviceFile.readBytes())
        // Ein neues Gerät hält den Schlüssel des Ordners nicht für den neuen öffentlichen Schlüssel.
        try {
            swapped.unlock("correct horse battery staple")
            fail()
        } catch (e: SyncException) {
        }
    }

    @Test fun refusesNewerFormat() {
        val root = tempDir()
        File(root, "Strawberrytag-Sync").mkdirs()
        File(root, "Strawberrytag-Sync/manifest.json").writeText("""{"format":"strawberrytag-sync","version":2,"min_reader_version":2,"encryption":"none"}""")
        try {
            SyncFolder(FileSyncDir(root)).open()
            fail()
        } catch (e: SyncException) {
            assertEquals(UiText.Res(R.string.sync_too_new), e.text)
        }
    }

    @Test fun twoDevicesMergeLastWriterWins() {
        val root = tempDir()
        SyncFolder(FileSyncDir(root)).create(null)
        var wall = System.currentTimeMillis()
        val storeA = ResumeStore(now = { wall }, deviceId = devA)
        val storeB = ResumeStore(now = { wall }, deviceId = devB)
        val clockA = SyncClock(devA) { wall }
        val clockB = SyncClock(devB) { wall }
        SyncRun.attachClock(storeA, clockA)
        SyncRun.attachClock(storeB, clockB)
        val folderA = SyncFolder(FileSyncDir(root)).apply { open() }
        val folderB = SyncFolder(FileSyncDir(root)).apply { open() }
        fun local(store: ResumeStore, work: String, pos: Long) =
            store.setLocal(ResumeRecord(work = work, kind = ResumeRecord.KIND_AUDIOBOOK, track = "t", posMs = pos), commit = true)

        local(storeA, "work:1", 1000)
        local(storeA, "work:2", 2000)
        SyncRun.run(storeA, clockA, folderA, null, "a")
        wall += 1000
        local(storeB, "work:2", 2500) // B hört später weiter
        val resultB = SyncRun.run(storeB, clockB, folderB, null, "b")
        assertEquals(1, resultB.applied) // work:1 übernommen, work:2 von B ist neuer
        assertEquals(2500L, storeB.get("work:2")!!.posMs)
        assertEquals(1000L, storeB.get("work:1")!!.posMs)

        val resultA = SyncRun.run(storeA, clockA, folderA, null, "a")
        assertEquals(1, resultA.applied)
        assertEquals(2500L, storeA.get("work:2")!!.posMs)
        // Erneuter Lauf ändert nichts.
        assertEquals(0, SyncRun.run(storeA, clockA, folderA, null, "a").applied)
        assertFalse(SyncRun.run(storeB, clockB, folderB, null, "b").wrote)

        // Neue lokale Änderung nach Übernahme ist neuer als die übernommene, auch bei gleicher Wanduhr.
        local(storeA, "work:2", 2600)
        assertTrue(ResumeRecord.compareClock(storeA.get("work:2")!!.t, storeB.get("work:2")!!.t) > 0)
        SyncRun.run(storeA, clockA, folderA, null, "a")
        SyncRun.run(storeB, clockB, folderB, null, "b")
        assertEquals(2600L, storeB.get("work:2")!!.posMs)
    }

    @Test fun alternativeKeysAreSynced() {
        val r = record("mbalbum:abc", 1000, SyncTimestamp(1_800_000_000_000L, 0, "0123456789abcdef0123456789abcdef")).copy(workAlt = "album:a|b", trackAlt = "meta:x")
        val map = SyncFolder.recordToMap(r)
        assertEquals("album:a|b", map["work_alt"])
        assertEquals(r, SyncFolder.recordFromMap(map))
        // Ohne zweiten Schlüssel sieht der Eintrag aus wie bisher.
        assertFalse(SyncFolder.recordToMap(r.copy(workAlt = "", trackAlt = "")).containsKey("work_alt"))
    }

    @Test fun jsonWithTooManyValuesIsRefused() {
        assertNotNull(SyncJson.parseObject("{\"a\":[" + "1,".repeat(1000) + "1]}"))
        assertNull(SyncJson.parseObject("{\"a\":[" + "1,".repeat(SyncJson.MAX_VALUES) + "1]}"))
        assertNull(SyncJson.parseObject("{\"a\":" + "[".repeat(100_000)))
    }
}
