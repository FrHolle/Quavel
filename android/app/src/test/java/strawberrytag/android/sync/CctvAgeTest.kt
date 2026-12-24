package strawberrytag.android.sync

import java.io.ByteArrayOutputStream
import java.io.File
import java.security.MessageDigest
import java.util.zip.Inflater
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.R
import strawberrytag.android.uiText

/**
 * Die Testdateien des age-Projekts (C2SP/CCTV, `tests/data/sync/cctv-age/`, ohne Armor und ML-KEM):
 * Jede Datei sagt, ob sie sich entschlüsseln lassen muss (und mit welchem Ergebnis) oder abgelehnt werden muss.
 */
class CctvAgeTest {

    private class Vector(val name: String, val headers: List<Pair<String, String>>, val body: ByteArray) {
        fun first(key: String) = headers.firstOrNull { it.first == key }?.second
        fun all(key: String) = headers.filter { it.first == key }.map { it.second }
    }

    private fun dir(): File = listOf("../../tests/data/sync/cctv-age", "../tests/data/sync/cctv-age").map(::File).first { it.isDirectory }

    private fun parse(file: File): Vector {
        val data = file.readBytes()
        var position = 0
        val headers = mutableListOf<Pair<String, String>>()
        while (true) {
            val end = (position until data.size).first { data[it] == '\n'.code.toByte() }
            val line = String(data, position, end - position, Charsets.UTF_8)
            position = end + 1
            if (line.isEmpty()) break
            headers += line.substringBefore(": ") to line.substringAfter(": ")
        }
        var body = data.copyOfRange(position, data.size)
        if (headers.any { it.first == "compressed" && it.second == "zlib" }) {
            val inflater = Inflater().apply { setInput(body) }
            val out = ByteArrayOutputStream()
            val buffer = ByteArray(64 * 1024)
            while (!inflater.finished()) out.write(buffer, 0, inflater.inflate(buffer))
            body = out.toByteArray()
        }
        return Vector(file.name, headers, body)
    }

    private fun decrypt(v: Vector): ByteArray {
        val identities = v.all("identity").mapNotNull(Age::decodeIdentity)
        val passphrase = v.first("passphrase")
        if (identities.isEmpty() && passphrase != null) return Age.decryptWithPassphrase(v.body, passphrase)
        var last: SyncException? = null
        for (identity in identities) {
            try {
                return Age.decryptWithIdentity(v.body, identity)
            } catch (e: SyncException) {
                last = e
            }
        }
        throw last ?: SyncException(R.string.age_bad_key)
    }

    private fun sha256(data: ByteArray) = MessageDigest.getInstance("SHA-256").digest(data).joinToString("") { "%02x".format(it) }

    @Test fun allVectors() {
        val files = dir().listFiles()!!.filter { it.isFile && it.name != "README.md" }.sortedBy { it.name }
        assertTrue("zu wenige Testdateien: ${files.size}", files.size >= 90)
        val wrong = mutableListOf<String>()
        var successes = 0
        for (file in files) {
            val v = parse(file)
            val expect = v.first("expect")
            val result = try {
                Result.success(decrypt(v))
            } catch (e: SyncException) {
                Result.failure(e)
            }
            if (expect == "success") {
                successes++
                val plaintext = result.getOrNull()
                when {
                    plaintext == null -> wrong += "${v.name}: abgelehnt (${result.exceptionOrNull()?.uiText()})"
                    sha256(plaintext) != v.first("payload") -> wrong += "${v.name}: falscher Inhalt"
                }
            } else if (result.isSuccess) {
                wrong += "${v.name}: angenommen, erwartet „$expect“"
            }
        }
        assertEquals(wrong.joinToString("\n"), 0, wrong.size)
        assertTrue(successes >= 10)
    }
}
