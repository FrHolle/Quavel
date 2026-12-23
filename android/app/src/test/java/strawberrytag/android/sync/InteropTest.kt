package strawberrytag.android.sync

import java.io.File
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Test
import strawberrytag.android.resume.ResumeRecord

/**
 * Austausch mit dem Desktop: `tests/data/sync/interop/` enthält Dateien, die beide Seiten verschlüsselt haben (siehe README.md dort).
 * Jede Seite entschlüsselt die Dateien der anderen und ihre eigenen älteren, so bleiben Dateien und Ordner älterer Versionen lesbar.
 * Gegenstück am Desktop: `SyncInteropTest` in `tests/src/sync_test.cpp`.
 */
class InteropTest {
    private val devA = "a".repeat(32)
    private val devB = "b".repeat(32)
    private val passphrase = "correct horse battery"
    private val folderPassphrase = "interop folder passphrase"
    private val sizes = listOf(0, 65536, 140000)

    private fun dir(): File = listOf("../../tests/data/sync/interop", "../tests/data/sync/interop").map(::File).first { it.isDirectory }

    private fun pattern(size: Int) = ByteArray(size) { ((it * 7) and 0xff).toByte() }

    private fun identity(): ByteArray = Age.decodeIdentity(File(dir(), "identity.txt").readText())!!

    /** Gleiche Einträge wie `InteropRecords` am Desktop. */
    private fun records(deviceId: String) = listOf(
        record("mbalbum:interop-1", 123456, SyncTimestamp(1765530000000, 7, deviceId)),
        record("album:Autor|Hörbuch ü", 654321, SyncTimestamp(1765530001000, 0, deviceId)),
    )

    private fun record(work: String, posMs: Long, t: SyncTimestamp) = ResumeRecord(
        work = work, kind = ResumeRecord.KIND_AUDIOBOOK, track = "meta:a|b|1|1|c|100", posMs = posMs, trackDurMs = 600000,
        state = ResumeRecord.STATE_IN_PROGRESS, t = t.toString(),
    )

    private fun expectFiles(side: String, deviceId: String) {
        val identity = identity()
        for (size in sizes) {
            val name = "$side-x25519-$size.age"
            val ciphertext = File(dir(), name).readBytes()
            assertTrue(name, Age.isAgeFile(ciphertext))
            assertArrayEquals(name, pattern(size), Age.decryptWithIdentity(ciphertext, identity))
        }
        assertArrayEquals(pattern(70000), Age.decryptWithPassphrase(File(dir(), "$side-scrypt.age").readBytes(), passphrase))

        // Ein ganzer verschlüsselter Sync-Ordner: mit der Passphrase beitreten und die Gerätedatei lesen.
        val folder = SyncFolder(FileSyncDir(File(dir(), "$side-folder"))).apply { open() }
        assertTrue(folder.encrypted)
        val folderIdentity = folder.unlock(folderPassphrase)
        folder.checkEncryptionKept(folderIdentity)
        assertTrue(folder.isKeyOfFolder(folderIdentity))
        val read = folder.readDevice(deviceId, folderIdentity)
        val expected = records(deviceId)
        assertEquals(expected.size, read.size)
        for (record in expected) {
            val found = read.firstOrNull { it.work == record.work }
            assertNotNull(record.work, found)
            assertEquals(record.posMs, found!!.posMs)
            assertEquals(record.track, found.track)
            assertEquals(record.trackDurMs, found.trackDurMs)
            assertEquals(record.kind, found.kind)
            assertEquals(record.t, found.t)
        }
    }

    @Test fun decryptsDesktopFiles() = expectFiles("desktop", devA)

    @Test fun decryptsOwnOlderFiles() = expectFiles("android", devB)

    /** Schreibt die Android-Dateien in `tests/data/sync/interop/` neu, wenn STRAWBERRYTAG_SYNC_INTEROP_WRITE gesetzt ist. */
    @Test fun writesAndroidFiles() {
        assumeTrue(!System.getenv("STRAWBERRYTAG_SYNC_INTEROP_WRITE").isNullOrEmpty())
        val recipient = Age.recipientOf(identity())
        for (size in sizes) File(dir(), "android-x25519-$size.age").writeBytes(Age.encryptToRecipient(pattern(size), recipient))
        File(dir(), "android-scrypt.age").writeBytes(Age.encryptWithPassphrase(pattern(70000), passphrase, 10))
        val root = File(dir(), "android-folder")
        root.deleteRecursively()
        root.mkdirs()
        val folder = SyncFolder(FileSyncDir(root))
        val folderIdentity = folder.create(folderPassphrase)!!
        assertTrue(folder.writeOwnDevice(devB, records(devB), folderIdentity, "interop-test"))
    }
}
