package strawberrytag.android.sync

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test

/**
 * Die selbst geschriebene Kryptografie gegen die Testwerte der RFCs und gegen Dateien, die age ablehnen muss.
 * Die Ablehnungsfälle sind den Testdateien des age-Projekts (C2SP/CCTV) nachgebaut.
 */
class AgeVectorTest {
    private fun hex(s: String) = ByteArray(s.length / 2) { s.substring(2 * it, 2 * it + 2).toInt(16).toByte() }

    // RFC 7748, Abschnitt 5.2

    @Test fun x25519Rfc7748Vectors() {
        assertArrayEquals(
            hex("c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552"),
            X25519.scalarMult(hex("a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4"), hex("e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c")),
        )
        assertArrayEquals(
            hex("95cbde9476e8907d7aade45cb4b873f88b595a68799fa152e6f8f7647aac7957"),
            X25519.scalarMult(hex("4b66e9d4d1b4673c5ad22691957d6af5c11b6421e0ea01d42ca4169e7918ba0d"), hex("e5210f12786811d3f4b7959d0538ae2c31dbe7106fc03c3efc4cd549c715a493")),
        )
    }

    /** RFC 7748, Abschnitt 5.2: k = u = 9, dann k = X25519(k, u), u = altes k; nach 1 und nach 1000 Runden. */
    @Test fun x25519Rfc7748Iterations() {
        var k = ByteArray(32).also { it[0] = 9 }
        var u = k.copyOf()
        for (i in 1..1000) {
            val next = X25519.scalarMult(k, u)
            u = k
            k = next
            if (i == 1) assertArrayEquals(hex("422c8e7a6227d7bca1350b3e2bb7279f7897b87bb6854b783c60e80311ae3079"), k)
        }
        assertArrayEquals(hex("684cf59ba83309552800ef566f2f4d3c1c3887c49360e3875f2eb94d99532c51"), k)
    }

    /** Punkte kleiner Ordnung ergeben einen gemeinsamen Schlüssel aus lauter Nullen; der wird abgelehnt. */
    @Test fun x25519RejectsAllZeroSharedSecret() {
        val secret = Age.newIdentity()
        val lowOrder = listOf(
            "0000000000000000000000000000000000000000000000000000000000000000",
            "0100000000000000000000000000000000000000000000000000000000000000",
            "e0eb7a7c3b41b8ae1656e3faf19fc46ada098deb9c32b1fd866205165f49b800",
            "5f9c95bca3508c24b1d0b1559c83ef5b04445cc4581c8e86d8224eddd09f1157",
            "ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
            "edffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
            "eeffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
        )
        for (point in lowOrder) assertNull(point, X25519.sharedSecret(secret, hex(point)))
    }

    @Test fun constantTimeEquals() {
        assertTrue(Age.constantTimeEquals(hex("0102"), hex("0102")))
        assertFalse(Age.constantTimeEquals(hex("0102"), hex("0103")))
        assertFalse(Age.constantTimeEquals(hex("0102"), hex("01")))
    }

    // Dateien, die abgelehnt werden müssen

    private val identity = ByteArray(32) { (it + 1).toByte() }
    private val recipient = Age.recipientOf(identity)
    private val fileKey = ByteArray(16) { (0x20 + it).toByte() }

    private class Chunk(val plaintext: ByteArray, val last: Boolean)

    private fun nonce(counter: Long, last: Boolean) = ByteArray(12).also {
        for (i in 0 until 8) it[10 - i] = (counter ushr (8 * i)).toByte()
        it[11] = if (last) 1 else 0
    }

    private fun x25519Stanza(ephemeralSecret: ByteArray = ByteArray(32) { 0x42 }, ephemeralPublic: ByteArray = X25519.publicKey(ephemeralSecret)): String {
        val shared = X25519.sharedSecret(ephemeralSecret, recipient)!!
        val body = Age.seal(Age.hkdf(shared, ephemeralPublic + recipient, "age-encryption.org/v1/X25519"), ByteArray(12), fileKey)
        return "-> X25519 ${Age.b64(ephemeralPublic)}\n${Age.b64(body)}\n"
    }

    /** Baut eine Datei mit beliebigem Kopf; MAC und Nutzdaten stimmen, solange nichts anderes angegeben ist. */
    private fun build(stanzas: String, chunks: List<Chunk>, version: String = "age-encryption.org/v1", breakMac: Boolean = false): ByteArray {
        val header = "$version\n$stanzas---".toByteArray(Charsets.ISO_8859_1)
        val mac = Age.hmac(Age.hkdf(fileKey, ByteArray(0), "header"), header).also { if (breakMac) it[0] = (it[0].toInt() xor 1).toByte() }
        val payloadNonce = ByteArray(16) { 7 }
        val payloadKey = Age.hkdf(fileKey, payloadNonce, "payload")
        var out = header + " ${Age.b64(mac)}\n".toByteArray(Charsets.ISO_8859_1) + payloadNonce
        chunks.forEachIndexed { i, c -> out += Age.seal(payloadKey, nonce(i.toLong(), c.last), c.plaintext) }
        return out
    }

    private fun rejects(name: String, data: ByteArray) {
        try {
            Age.decryptWithIdentity(data, identity)
            fail("nicht abgelehnt: $name")
        } catch (e: SyncException) {
        }
    }

    private val hello = Chunk("hello".toByteArray(), true)
    private val full = ByteArray(64 * 1024) { 1 }

    @Test fun acceptsTheValidBuilds() {
        assertArrayEquals("hello".toByteArray(), Age.decryptWithIdentity(build(x25519Stanza(), listOf(hello)), identity))
        assertArrayEquals(ByteArray(0), Age.decryptWithIdentity(build(x25519Stanza(), listOf(Chunk(ByteArray(0), true))), identity))
        assertArrayEquals(full + "x".toByteArray(), Age.decryptWithIdentity(build(x25519Stanza(), listOf(Chunk(full, false), Chunk("x".toByteArray(), true))), identity))
        // Ein voller letzter Block ist erlaubt.
        assertArrayEquals(full, Age.decryptWithIdentity(build(x25519Stanza(), listOf(Chunk(full, true))), identity))
    }

    @Test fun rejectsBrokenHeaders() {
        val stanza = x25519Stanza()
        rejects("falsche Version", build(stanza, listOf(hello), version = "age-encryption.org/v2"))
        rejects("falscher MAC", build(stanza, listOf(hello), breakMac = true))
        rejects("keine Empfänger-Zeile", build("", listOf(hello)))
        rejects("leeres Argument", build(stanza.replace("-> X25519 ", "-> X25519  "), listOf(hello)))
        rejects("zusätzliches Argument", build(stanza.replaceFirst("\n", " extra\n"), listOf(hello)))
        // Ein Rumpf von genau 64 Zeichen braucht eine leere Zeile danach.
        rejects("fehlende Leerzeile nach 64 Zeichen", build(stanza.lines()[0] + "\n" + Age.b64(ByteArray(48)) + "\n", listOf(hello)))
        rejects("Rumpfzeile länger als 64 Zeichen", build(stanza.lines()[0] + "\n" + Age.b64(ByteArray(51)) + "\n", listOf(hello)))
        rejects("Rumpf mit falscher Länge", build(stanza.lines()[0] + "\n" + Age.b64(ByteArray(33)) + "\n", listOf(hello)))
        // Nicht kanonisches Base64: die ungenutzten Bits des letzten Zeichens sind gesetzt.
        val publicB64 = Age.b64(X25519.publicKey(ByteArray(32) { 0x42 }))
        val last = publicB64.last()
        val changed = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/".let { it[(it.indexOf(last) xor 1)] }
        rejects("nicht kanonisches Base64", build(stanza.replace(publicB64, publicB64.dropLast(1) + changed), listOf(hello)))
        rejects("Base64 mit Auffüllung", build(stanza.replace(publicB64, "$publicB64="), listOf(hello)))
        rejects("Kopf ohne Nutzdaten", build(stanza, emptyList()).let { it.copyOf(it.size - 16) })
    }

    @Test fun rejectsLowOrderEphemeralKey() {
        // Der gemeinsame Schlüssel wäre null; dazu passt kein Dateischlüssel.
        val zeros = "-> X25519 ${Age.b64(ByteArray(32))}\n${Age.b64(ByteArray(32))}\n"
        rejects("Punkt kleiner Ordnung", build(zeros, listOf(hello)))
    }

    @Test fun rejectsBrokenPayloads() {
        val stanza = x25519Stanza()
        rejects("letzter Block nicht markiert", build(stanza, listOf(Chunk("hello".toByteArray(), false))))
        rejects("leerer letzter Block nach vollem", build(stanza, listOf(Chunk(full, false), Chunk(ByteArray(0), true))))
        rejects("voller Block als letzter markiert, danach noch einer", build(stanza, listOf(Chunk(full, true), Chunk("x".toByteArray(), true))))
        rejects("abgeschnitten an der Blockgrenze", build(stanza, listOf(Chunk(full, false))))
        rejects("Daten nach dem letzten Block", build(stanza, listOf(hello)) + ByteArray(1))
        rejects("vertauschte Blöcke", build(stanza, listOf(Chunk(full, false), Chunk("x".toByteArray(), true))).let { data ->
            // Den ersten Block an das Ende kopieren reicht nicht; stattdessen den Zähler verletzen: zweimal Block 0.
            val first = data.copyOfRange(data.size - (17 + full.size + 16), data.size - 17)
            data.copyOf(data.size - 17) + first
        })
    }

    @Test fun rejectsBrokenScryptStanzas() {
        val salt = Age.b64(ByteArray(16) { 3 })
        val body = Age.b64(ByteArray(32))
        fun withPassphrase(name: String, stanzas: String) {
            try {
                Age.decryptWithPassphrase(build(stanzas, listOf(hello)), "passphrase")
                fail("nicht abgelehnt: $name")
            } catch (e: SyncException) {
            }
        }
        withPassphrase("Arbeitsfaktor zu hoch", "-> scrypt $salt 21\n$body\n")
        withPassphrase("Arbeitsfaktor mit führender Null", "-> scrypt $salt 08\n$body\n")
        withPassphrase("Arbeitsfaktor fehlt", "-> scrypt $salt\n$body\n")
        withPassphrase("Salz zu kurz", "-> scrypt ${Age.b64(ByteArray(15))} 10\n$body\n")
        withPassphrase("scrypt nicht allein", "-> scrypt $salt 10\n$body\n" + x25519Stanza())
        // Mit dem Schlüssel entschlüsseln, obwohl eine scrypt-Zeile dabei ist: ablehnen.
        rejects("scrypt neben X25519", build(x25519Stanza() + "-> scrypt $salt 10\n$body\n", listOf(hello)))
    }
}
