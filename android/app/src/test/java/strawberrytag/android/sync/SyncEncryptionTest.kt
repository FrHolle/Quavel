package strawberrytag.android.sync

import java.io.File
import java.nio.file.Files
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.resume.ResumeRecord
import strawberrytag.android.resume.ResumeStore

/**
 * Geänderte Dateien im geteilten Ordner und die Verschlüsselungsfunktionen mit bekannten Werten.
 * Gleiche Fälle wie in `tests/src/sync_test.cpp` am Desktop.
 */
class SyncEncryptionTest {
    private val devA = "a".repeat(32)
    private val devB = "b".repeat(32)
    private val work = "album:author|book"

    private fun hex(s: String) = ByteArray(s.length / 2) { s.substring(2 * it, 2 * it + 2).toInt(16).toByte() }

    private fun pattern(size: Int) = ByteArray(size) { ((it * 7) and 0xff).toByte() }

    private fun tempDir(): File = Files.createTempDirectory("strawberrytag-sync").toFile().also { it.deleteOnExit() }

    private fun record(work: String, posMs: Long, t: SyncTimestamp) = ResumeRecord(
        work = work, kind = ResumeRecord.KIND_AUDIOBOOK, track = "meta:a|b|1|1|c|100", posMs = posMs, trackDurMs = 600000, t = t.toString(),
    )

    private fun payloadStart(data: ByteArray): Int {
        val text = String(data, Charsets.ISO_8859_1)
        return text.indexOf('\n', text.indexOf("--- ")) + 1
    }

    private fun rejects(data: ByteArray, identity: ByteArray) {
        try {
            Age.decryptWithIdentity(data, identity)
            fail("nicht abgelehnt: ${data.size} Bytes")
        } catch (e: SyncException) {
            assertTrue(e.text is UiText.Res)
        }
    }

    /** RFC 5869, Anhang A.1 und A.3 (leeres Salz), jeweils die ersten 32 Bytes: so viele leitet age ab. */
    @Test fun hkdfRfc5869() {
        val ikm = ByteArray(22) { 0x0b }
        val info = String(hex("f0f1f2f3f4f5f6f7f8f9"), Charsets.ISO_8859_1)
        assertArrayEquals(hex("3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf"), Age.hkdf(ikm, hex("000102030405060708090a0b0c"), info))
        assertArrayEquals(hex("8da4e775a563c18f715f802a063c5a31b8a11f5c5ee1879ec3454e5f3c738d2d"), Age.hkdf(ikm, ByteArray(0), ""))
    }

    /** RFC 8439, Abschnitt 2.8.2. */
    @Test fun chacha20Poly1305Rfc8439() {
        val key = hex("808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f")
        val nonce = hex("070000004041424344454647")
        val plaintext = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen would be it.".toByteArray()
        // Ohne zusätzliche Daten (age nutzt keine), deshalb andere Prüfsumme als im RFC; der Schlüsselstrom ist derselbe.
        val sealed = Age.seal(key, nonce, plaintext)
        assertEquals(plaintext.size + 16, sealed.size)
        assertArrayEquals(hex("d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e8ca9671282fafb69da92728b1a71de0a9e060b2905d6a5b67ecd3b3692ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc3ff4def08e4b7a9de576d26586cec64b6116"), sealed.copyOf(plaintext.size))
        assertArrayEquals(plaintext, Age.open(key, nonce, sealed))
        assertEquals(null, Age.open(key, nonce, sealed.copyOf().also { it[0] = (it[0].toInt() xor 1).toByte() }))
    }

    @Test fun refusesEmptyAndIncompleteFiles() {
        val identity = Age.newIdentity()
        val ciphertext = Age.encryptToRecipient("x".toByteArray(), Age.recipientOf(identity))
        val start = payloadStart(ciphertext)
        assertFalse(Age.isAgeFile(ByteArray(0)))
        for (data in listOf(ByteArray(0), "age-encryption.org/v1\n".toByteArray(), ciphertext.copyOf(start - 1), ciphertext.copyOf(start), ciphertext.copyOf(start + 16), ciphertext.copyOf(start + 31))) {
            rejects(data, identity)
            try {
                Age.decryptWithPassphrase(data, "passphrase")
                fail()
            } catch (e: SyncException) {
            }
        }
    }

    @Test fun usesFreshRandomness() {
        val identity = Age.newIdentity()
        assertEquals(32, identity.size)
        assertFalse(identity.contentEquals(Age.newIdentity()))
        assertFalse(identity.contentEquals(ByteArray(32)))
        val recipient = Age.recipientOf(identity)
        val a = Age.encryptToRecipient(pattern(1000), recipient)
        val b = Age.encryptToRecipient(pattern(1000), recipient)
        val linesA = String(a, Charsets.ISO_8859_1).split('\n')
        val linesB = String(b, Charsets.ISO_8859_1).split('\n')
        assertEquals(linesA[0], linesB[0])
        assertNotEquals(linesA[1], linesB[1]) // „-> X25519 <flüchtiger öffentlicher Schlüssel>“
        assertNotEquals(linesA[2], linesB[2]) // verpackter Dateischlüssel
        assertNotEquals(linesA[3], linesB[3]) // MAC des Kopfs
        assertFalse(a.copyOfRange(payloadStart(a), payloadStart(a) + 16).contentEquals(b.copyOfRange(payloadStart(b), payloadStart(b) + 16)))
        val s1 = String(Age.encryptWithPassphrase("x".toByteArray(), "passphrase", 10), Charsets.ISO_8859_1).split('\n')[1]
        val s2 = String(Age.encryptWithPassphrase("x".toByteArray(), "passphrase", 10), Charsets.ISO_8859_1).split('\n')[1]
        assertNotEquals(s1, s2)
    }

    @Test fun refusesEncryptedFileOfAnotherDevice() {
        val root = tempDir()
        val folder = SyncFolder(FileSyncDir(root))
        val identity = folder.create("correct horse battery staple", scryptLogN = 10)!!
        folder.writeOwnDevice(devA, listOf(record("work:a", 1000, SyncTimestamp(3000, 0, devA))), identity, "test")
        File(root, "Strawberrytag-Sync/devices/$devA/resume.json.age").copyTo(File(root, "Strawberrytag-Sync/devices/$devB/resume.json.age"))
        try {
            folder.readDevice(devB, identity)
            fail()
        } catch (e: SyncException) {
            assertEquals(UiText.Res(R.string.sync_device_file_foreign), e.text)
        }
    }

    /** Eine Datei, die nur für den öffentlichen Schlüssel verschlüsselt ist, hat keinen Nachweis. */
    @Test fun refusesFileWithoutProof() {
        val root = tempDir()
        val folder = SyncFolder(FileSyncDir(root))
        val identity = folder.create("correct horse battery staple", scryptLogN = 10)!!
        val records = listOf(record(work, 42000, SyncTimestamp(3000, 1, devA)))
        folder.writeOwnDevice(devA, records, identity, "test")
        val file = File(root, "Strawberrytag-Sync/devices/$devA/resume.json.age")
        val good = file.readBytes()
        assertEquals(1, folder.readDevice(devA, identity).size)
        // Ältere Versionen übergehen den Nachweis.
        Age.decryptWithIdentity(good, identity)

        val without = Age.encryptToRecipient(SyncFolder.encodeRecords(devA, records, "test"), folder.recipient!!)
        val text = String(good, Charsets.ISO_8859_1)
        val proof = text.substring(text.indexOf("-> strawberrytag-proof"), text.indexOf("--- "))
        val moved = String(without, Charsets.ISO_8859_1).let { it.replaceFirst("--- ", "$proof--- ") }.toByteArray(Charsets.ISO_8859_1)
        for (data in listOf(without, moved)) {
            file.writeBytes(data)
            try {
                folder.readDevice(devA, identity)
                fail()
            } catch (e: SyncException) {
                assertEquals(UiText.Res(R.string.age_no_proof), e.text)
            }
        }

        // Die eigene Datei einer älteren Version wird mit Nachweis neu geschrieben, auch bei gleichen Positionen.
        file.writeBytes(without)
        assertTrue(folder.writeOwnDevice(devA, records, identity, "test"))
        assertEquals(1, folder.readDevice(devA, identity).size)
        assertFalse(folder.writeOwnDevice(devA, records, identity, "test"))
    }

    /** Eine alte Datei eines Geräts, zurück in den Ordner gelegt, bringt keine alte Position zurück: der neuere Zeitstempel gewinnt. */
    @Test fun ignoresReplayedOldFile() {
        val root = tempDir()
        val folderA = SyncFolder(FileSyncDir(root))
        val identity = folderA.create("correct horse battery staple", scryptLogN = 10)!!
        val fileA = File(root, "Strawberrytag-Sync/devices/$devA/resume.json.age")
        var wall = System.currentTimeMillis()
        val storeB = ResumeStore(now = { wall }, deviceId = devB)
        val clockB = SyncClock(devB) { wall }
        SyncRun.attachClock(storeB, clockB)
        val folderB = SyncFolder(FileSyncDir(root)).apply { open() }

        folderA.writeOwnDevice(devA, listOf(record(work, 1000, SyncTimestamp(wall, 0, devA))), identity, "a")
        val oldFile = fileA.readBytes()
        assertEquals(1, SyncRun.run(storeB, clockB, folderB, identity, "b").applied)
        wall += 60_000
        folderA.writeOwnDevice(devA, listOf(record(work, 90000, SyncTimestamp(wall, 0, devA))), identity, "a")
        assertEquals(1, SyncRun.run(storeB, clockB, folderB, identity, "b").applied)
        assertEquals(90000L, storeB.get(work)!!.posMs)

        fileA.writeBytes(oldFile)
        val result = SyncRun.run(storeB, clockB, folderB, identity, "b")
        assertEquals(0, result.applied)
        assertTrue(result.errors.isEmpty())
        assertEquals(90000L, storeB.get(work)!!.posMs)
    }

    /** Eine Datei, die sich nicht entschlüsseln lässt, wird gemeldet und ändert nichts: die eigenen Positionen bleiben, die eigene Datei wird neu geschrieben. */
    @Test fun keepsLocalPositionsOnDecryptionErrors() {
        val root = tempDir()
        val folderA = SyncFolder(FileSyncDir(root))
        val identity = folderA.create("correct horse battery staple", scryptLogN = 10)!!
        val wall = System.currentTimeMillis()
        folderA.writeOwnDevice(devA, listOf(record(work, 1000, SyncTimestamp(wall + 1000, 0, devA))), identity, "a")
        val fileA = File(root, "Strawberrytag-Sync/devices/$devA/resume.json.age")
        val fileB = File(root, "Strawberrytag-Sync/devices/$devB/resume.json.age")
        val good = fileA.readBytes()

        val storeB = ResumeStore(now = { wall }, deviceId = devB)
        val clockB = SyncClock(devB) { wall }
        SyncRun.attachClock(storeB, clockB)
        storeB.setLocal(ResumeRecord(work = work, kind = ResumeRecord.KIND_AUDIOBOOK, track = "t", posMs = 50000), commit = true)
        val folderB = SyncFolder(FileSyncDir(root)).apply { open() }

        val otherKey = Age.encryptToRecipient(
            SyncFolder.encodeRecords(devA, listOf(record(work, 1, SyncTimestamp(wall + 9000, 0, devA))), "x"), Age.recipientOf(Age.newIdentity()),
        )
        val broken = listOf(
            good.copyOf().also { it[it.size - 20] = (it[it.size - 20].toInt() xor 1).toByte() },
            good.copyOf(good.size - 1),
            good + byteArrayOf(0x78),
            ByteArray(0),
            otherKey,
            "not encrypted".toByteArray(),
        )
        for (data in broken) {
            fileA.writeBytes(data)
            val result = SyncRun.run(storeB, clockB, folderB, identity, "b")
            assertEquals(0, result.applied)
            assertEquals(1, result.errors.size)
            val error = result.errors[0] as UiText.Res
            assertEquals(R.string.sync_device_error, error.id)
            assertEquals(devA.take(8), error.args[0])
            assertTrue(error.toString(), error.args[1] is UiText.Res)
            assertEquals(50000L, storeB.get(work)!!.posMs)
            // Die Datei des anderen Geräts bleibt, wie sie ist: nur dieses Gerät schreibt sie.
            assertArrayEquals(data, fileA.readBytes())
        }

        // Die eigene Datei beschädigt: sie wird aus den Positionen dieses Geräts neu geschrieben, nichts geht verloren.
        fileB.writeBytes(good.copyOf(good.size / 2))
        assertTrue(SyncRun.run(storeB, clockB, folderB, identity, "b").wrote)
        assertEquals(50000L, folderB.readDevice(devB, identity).single().posMs)
    }
}
