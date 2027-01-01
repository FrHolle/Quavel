package strawberrytag.android.sync

import java.io.ByteArrayOutputStream
import java.security.SecureRandom
import java.util.Base64
import javax.crypto.Cipher
import javax.crypto.Mac
import javax.crypto.spec.IvParameterSpec
import javax.crypto.spec.SecretKeySpec
import androidx.annotation.StringRes
import strawberrytag.android.R
import strawberrytag.android.TextException

/** Fehler des Sync mit einer Meldung für die Oberfläche. */
open class SyncException(@StringRes id: Int, vararg args: Any) : TextException(id, *args)

/**
 * Das age-Format, Version 1 (https://c2sp.org/age), mit X25519- und scrypt-Empfängern.
 * Gleiche Regeln wie `src/sync/syncage.cpp` am Desktop, so lassen sich die Dateien auch mit `age` entschlüsseln.
 */
object Age {
    const val FILE_KEY_SIZE = 16
    const val MAX_SCRYPT_LOG_N = 20
    /** Arbeitsfaktor beim Verschlüsseln mit Passphrase: 64 MiB, das schaffen auch Telefone. */
    const val DEFAULT_SCRYPT_LOG_N = 16

    private const val VERSION_LINE = "age-encryption.org/v1"
    private const val X25519_LABEL = "age-encryption.org/v1/X25519"
    private const val SCRYPT_LABEL = "age-encryption.org/v1/scrypt"
    private const val PROOF_TYPE = "strawberrytag-proof"
    private const val PROOF_LABEL = "strawberrytag-sync/v1/proof"
    private const val IDENTITY_HRP = "age-secret-key-"
    private const val RECIPIENT_HRP = "age"
    private const val COLUMNS = 64
    private const val NONCE_SIZE = 16
    private const val TAG_SIZE = 16
    private const val CHUNK_SIZE = 64 * 1024
    private const val SALT_SIZE = 16

    private val random = SecureRandom()

    fun newIdentity(): ByteArray = randomBytes(X25519.KEY_SIZE)

    fun recipientOf(identity: ByteArray): ByteArray = X25519.publicKey(identity)

    fun encodeIdentity(identity: ByteArray): String = Bech32.encode(IDENTITY_HRP, identity).uppercase()

    fun decodeIdentity(text: String): ByteArray? =
        Bech32.decode(text.trim())?.takeIf { it.first == IDENTITY_HRP && it.second.size == X25519.KEY_SIZE }?.second

    fun encodeRecipient(recipient: ByteArray): String = Bech32.encode(RECIPIENT_HRP, recipient)

    fun decodeRecipient(text: String): ByteArray? =
        Bech32.decode(text.trim())?.takeIf { it.first == RECIPIENT_HRP && it.second.size == X25519.KEY_SIZE }?.second

    fun isAgeFile(data: ByteArray): Boolean = data.size > VERSION_LINE.length &&
        String(data, 0, VERSION_LINE.length + 1, Charsets.ISO_8859_1) == "$VERSION_LINE\n"

    fun encryptToRecipient(plaintext: ByteArray, recipient: ByteArray): ByteArray = encryptToX25519(plaintext, recipient, null)

    /**
     * Verschlüsselt für den eigenen öffentlichen Schlüssel, mit einem Nachweis, dass der Schreiber die Identität hat und nicht nur den
     * öffentlichen Schlüssel. Der Nachweis ist ein eigener Abschnitt im Kopf, den `age` und ältere Versionen übergehen.
     */
    fun encryptWithProof(plaintext: ByteArray, identity: ByteArray): ByteArray = encryptToX25519(plaintext, recipientOf(identity), identity)

    private fun encryptToX25519(plaintext: ByteArray, recipient: ByteArray, proofIdentity: ByteArray?): ByteArray {
        require(recipient.size == X25519.KEY_SIZE)
        val fileKey = randomBytes(FILE_KEY_SIZE)
        val ephemeral = randomBytes(X25519.KEY_SIZE)
        val ephemeralPublic = X25519.publicKey(ephemeral)
        val shared = X25519.sharedSecret(ephemeral, recipient) ?: throw SyncException(R.string.age_bad_recipient)
        val wrapKey = hkdf(shared, ephemeralPublic + recipient, X25519_LABEL)
        val stanzas = mutableListOf(Stanza(listOf("X25519", b64(ephemeralPublic)), seal(wrapKey, ByteArray(12), fileKey)))
        if (proofIdentity != null) stanzas += Stanza(listOf(PROOF_TYPE), proof(proofIdentity, fileKey))
        return encryptWithStanzas(plaintext, fileKey, stanzas)
    }

    fun encryptWithPassphrase(plaintext: ByteArray, passphrase: String, logN: Int = DEFAULT_SCRYPT_LOG_N): ByteArray {
        require(passphrase.isNotEmpty() && logN in 1..MAX_SCRYPT_LOG_N)
        val fileKey = randomBytes(FILE_KEY_SIZE)
        val salt = randomBytes(SALT_SIZE)
        val wrapKey = scrypt(passphrase, salt, logN)
        val stanza = Stanza(listOf("scrypt", b64(salt), logN.toString()), seal(wrapKey, ByteArray(12), fileKey))
        return encryptWithStanzas(plaintext, fileKey, listOf(stanza))
    }

    /** Nur wer die Identität hat, kann den Nachweis für den Dateischlüssel bilden; der Dateischlüssel sichert den Rest der Datei. */
    private fun proof(identity: ByteArray, fileKey: ByteArray): ByteArray = hmac(hkdf(identity, ByteArray(0), PROOF_LABEL), fileKey)

    fun decryptWithIdentity(ciphertext: ByteArray, identity: ByteArray): ByteArray = decryptX25519(ciphertext, identity, false)

    /** Wie [decryptWithIdentity], lehnt aber Dateien ohne gültigen Nachweis von [encryptWithProof] ab. */
    fun decryptWithProof(ciphertext: ByteArray, identity: ByteArray): ByteArray = decryptX25519(ciphertext, identity, true)

    private fun decryptX25519(ciphertext: ByteArray, identity: ByteArray, needsProof: Boolean): ByteArray {
        val header = parseHeader(ciphertext)
        if (identity.size != X25519.KEY_SIZE) throw SyncException(R.string.age_bad_key)
        val ownPublic = X25519.publicKey(identity)
        if (header.stanzas.any { it.args[0] == "scrypt" }) throw SyncException(R.string.age_uses_passphrase)
        for (stanza in header.stanzas) {
            if (stanza.args[0] != "X25519") continue
            val ephemeralPublic = if (stanza.args.size == 2) unb64(stanza.args[1]) else null
            if (ephemeralPublic == null || ephemeralPublic.size != X25519.KEY_SIZE || stanza.body.size != FILE_KEY_SIZE + TAG_SIZE) throw damaged()
            val shared = X25519.sharedSecret(identity, ephemeralPublic) ?: continue
            val wrapKey = hkdf(shared, ephemeralPublic + ownPublic, X25519_LABEL)
            val fileKey = open(wrapKey, ByteArray(12), stanza.body)
            if (fileKey != null && fileKey.size == FILE_KEY_SIZE) {
                if (needsProof) {
                    val proof = proof(identity, fileKey)
                    if (header.stanzas.none { it.args == listOf(PROOF_TYPE) && constantTimeEquals(it.body, proof) }) throw SyncException(R.string.age_no_proof)
                }
                return decryptPayload(ciphertext, header, fileKey)
            }
        }
        throw SyncException(R.string.age_other_key)
    }

    fun decryptWithPassphrase(ciphertext: ByteArray, passphrase: String): ByteArray {
        val header = parseHeader(ciphertext)
        val stanza = header.stanzas.singleOrNull()?.takeIf { it.args[0] == "scrypt" }
            ?: throw SyncException(R.string.age_no_passphrase)
        val salt = if (stanza.args.size == 3) unb64(stanza.args[1]) else null
        val logN = if (stanza.args.size == 3) stanza.args[2].toIntOrNull() else null
        if (salt == null || salt.size != SALT_SIZE || logN == null || logN.toString() != stanza.args[2] || stanza.body.size != FILE_KEY_SIZE + TAG_SIZE) throw damaged()
        if (logN < 1 || logN > MAX_SCRYPT_LOG_N) throw SyncException(R.string.age_too_expensive)
        val wrapKey = scrypt(passphrase, salt, logN)
        val fileKey = open(wrapKey, ByteArray(12), stanza.body)
        if (fileKey == null || fileKey.size != FILE_KEY_SIZE) throw SyncException(R.string.age_wrong_passphrase)
        return decryptPayload(ciphertext, header, fileKey)
    }

    // Format

    private class Stanza(val args: List<String>, val body: ByteArray)

    private class Header(val stanzas: List<Stanza>, val mac: ByteArray, val macInput: ByteArray, val payloadOffset: Int)

    private fun damaged() = SyncException(R.string.age_damaged)

    private fun encodeStanza(stanza: Stanza): String {
        val text = StringBuilder("-> ").append(stanza.args.joinToString(" ")).append('\n')
        val body = b64(stanza.body)
        var position = 0
        while (body.length - position >= COLUMNS) {
            text.append(body, position, position + COLUMNS).append('\n')
            position += COLUMNS
        }
        text.append(body, position, body.length).append('\n')
        return text.toString()
    }

    private fun parseHeader(data: ByteArray): Header {
        var position = 0
        fun nextLine(): String? {
            var end = position
            while (end < data.size && data[end] != '\n'.code.toByte()) end++
            if (end >= data.size) return null
            val line = String(data, position, end - position, Charsets.ISO_8859_1)
            position = end + 1
            return line
        }

        if (nextLine() != VERSION_LINE) throw SyncException(R.string.age_wrong_version)
        val stanzas = mutableListOf<Stanza>()
        while (true) {
            val lineStart = position
            val line = nextLine() ?: throw SyncException(R.string.age_incomplete)
            if (line.startsWith("--- ")) {
                val mac = unb64(line.substring(4))
                if (mac == null || mac.size != 32) throw damaged()
                return Header(stanzas, mac, data.copyOfRange(0, lineStart + 3), position)
            }
            if (!line.startsWith("-> ")) throw damaged()
            val args = line.substring(3).split(' ')
            // Argumente: nur sichtbare ASCII-Zeichen (VCHAR), wie die age-Spezifikation verlangt.
            if (args.any { arg -> arg.isEmpty() || arg.any { it.code < 33 || it.code > 126 } }) throw damaged()
            val bodyText = StringBuilder()
            while (true) {
                val bodyLine = nextLine()
                if (bodyLine == null || bodyLine.length > COLUMNS) throw damaged()
                bodyText.append(bodyLine)
                if (bodyLine.length < COLUMNS) break
            }
            stanzas += Stanza(args, unb64(bodyText.toString()) ?: throw damaged())
        }
    }

    private fun encryptWithStanzas(plaintext: ByteArray, fileKey: ByteArray, stanzas: List<Stanza>): ByteArray {
        val header = "$VERSION_LINE\n" + stanzas.joinToString("", transform = ::encodeStanza) + "---"
        val headerBytes = header.toByteArray(Charsets.ISO_8859_1)
        val mac = hmac(hkdf(fileKey, ByteArray(0), "header"), headerBytes)
        val nonce = randomBytes(NONCE_SIZE)
        val payloadKey = hkdf(fileKey, nonce, "payload")
        val out = ByteArrayOutputStream(plaintext.size + plaintext.size / CHUNK_SIZE * TAG_SIZE + 256)
        out.write(headerBytes)
        out.write(" ${b64(mac)}\n".toByteArray(Charsets.ISO_8859_1))
        out.write(nonce)
        var counter = 0L
        var position = 0
        while (true) {
            val size = minOf(CHUNK_SIZE, plaintext.size - position)
            val last = position + size >= plaintext.size
            out.write(seal(payloadKey, chunkNonce(counter, last), plaintext.copyOfRange(position, position + size)))
            position += size
            counter++
            if (last) break
        }
        return out.toByteArray()
    }

    private fun decryptPayload(data: ByteArray, header: Header, fileKey: ByteArray): ByteArray {
        val mac = hmac(hkdf(fileKey, ByteArray(0), "header"), header.macInput)
        if (!constantTimeEquals(mac, header.mac)) throw SyncException(R.string.age_modified)
        if (data.size < header.payloadOffset + NONCE_SIZE + TAG_SIZE) throw SyncException(R.string.age_incomplete)
        val nonce = data.copyOfRange(header.payloadOffset, header.payloadOffset + NONCE_SIZE)
        val payloadKey = hkdf(fileKey, nonce, "payload")
        var position = header.payloadOffset + NONCE_SIZE
        val out = ByteArrayOutputStream(data.size)
        var counter = 0L
        while (true) {
            val remaining = data.size - position
            val size = minOf(CHUNK_SIZE + TAG_SIZE, remaining)
            val last = remaining <= CHUNK_SIZE + TAG_SIZE
            val chunk = (if (size < TAG_SIZE) null else open(payloadKey, chunkNonce(counter, last), data.copyOfRange(position, position + size)))
                ?: throw SyncException(R.string.age_modified)
            // Nur eine leere Datei hat einen leeren letzten Block.
            if (last && chunk.isEmpty() && counter > 0) throw SyncException(R.string.age_modified)
            out.write(chunk)
            position += size
            counter++
            if (last) break
        }
        return out.toByteArray()
    }

    private fun chunkNonce(counter: Long, last: Boolean): ByteArray {
        val nonce = ByteArray(12)
        for (i in 0 until 8) nonce[10 - i] = (counter ushr (8 * i)).toByte()
        nonce[11] = if (last) 1 else 0
        return nonce
    }

    // Bausteine

    /** Vergleich in konstanter Zeit, damit die Laufzeit nichts über das richtige Prüfzeichen verrät. */
    internal fun constantTimeEquals(a: ByteArray, b: ByteArray): Boolean {
        if (a.size != b.size) return false
        var diff = 0
        for (i in a.indices) diff = diff or (a[i].toInt() xor b[i].toInt())
        return diff == 0
    }

    private fun randomBytes(size: Int) = ByteArray(size).also(random::nextBytes)

    internal fun b64(data: ByteArray): String = Base64.getEncoder().withoutPadding().encodeToString(data)

    /** Nur die kanonische Kodierung ohne Auffüllung, wie age sie verlangt. */
    internal fun unb64(text: String): ByteArray? {
        if (text.any { it == '=' || it == '\r' || it == ' ' || it == '\n' }) return null
        val data = try { Base64.getDecoder().decode(text) } catch (e: IllegalArgumentException) { return null }
        return if (b64(data) == text) data else null
    }

    internal fun hmac(key: ByteArray, data: ByteArray): ByteArray =
        Mac.getInstance("HmacSHA256").apply { init(SecretKeySpec(key, "HmacSHA256")) }.doFinal(data)

    /** HKDF-SHA256 (RFC 5869) für 32 Bytes; ein leeres Salz ist gleichbedeutend mit 32 Null-Bytes. */
    internal fun hkdf(ikm: ByteArray, salt: ByteArray, info: String): ByteArray {
        val prk = hmac(if (salt.isEmpty()) ByteArray(32) else salt, ikm)
        return hmac(prk, info.toByteArray(Charsets.ISO_8859_1) + byteArrayOf(1))
    }

    private fun scrypt(passphrase: String, salt: ByteArray, logN: Int): ByteArray {
        val runtime = Runtime.getRuntime()
        val free = runtime.maxMemory() - (runtime.totalMemory() - runtime.freeMemory())
        if (Scrypt.memoryNeeded(logN) + (16L shl 20) > free) throw SyncException(R.string.age_low_memory)
        return try {
            Scrypt.derive(passphrase.toByteArray(Charsets.UTF_8), SCRYPT_LABEL.toByteArray(Charsets.ISO_8859_1) + salt, logN)
        } catch (e: OutOfMemoryError) {
            throw SyncException(R.string.age_low_memory)
        }
    }

    private fun chacha(): Cipher = try {
        Cipher.getInstance("ChaCha20/Poly1305/NoPadding")
    } catch (e: Exception) {
        Cipher.getInstance("ChaCha20-Poly1305")
    }

    /** ChaCha20-Poly1305 (RFC 8439), das Prüfzeichen hängt am Ende. */
    internal fun seal(key: ByteArray, nonce: ByteArray, plaintext: ByteArray): ByteArray =
        chacha().apply { init(Cipher.ENCRYPT_MODE, SecretKeySpec(key, "ChaCha20"), IvParameterSpec(nonce)) }.doFinal(plaintext)

    internal fun open(key: ByteArray, nonce: ByteArray, ciphertext: ByteArray): ByteArray? = try {
        if (ciphertext.size < TAG_SIZE) null
        else chacha().apply { init(Cipher.DECRYPT_MODE, SecretKeySpec(key, "ChaCha20"), IvParameterSpec(nonce)) }.doFinal(ciphertext)
    } catch (e: javax.crypto.AEADBadTagException) {
        null
    }
}

/** Bech32 (BIP 173) ohne Längengrenze, wie age es nutzt. */
internal object Bech32 {
    private const val CHARSET = "qpzry9x8gf2tvdw0s3jn54khce6mua7l"
    private val GENERATOR = intArrayOf(0x3b6a57b2, 0x26508e6d, 0x1ea119fa, 0x3d4233dd, 0x2a1462b3)

    private fun polymod(values: List<Int>): Int {
        var checksum = 1
        for (value in values) {
            val top = checksum ushr 25
            checksum = ((checksum and 0x1ffffff) shl 5) xor value
            for (i in 0 until 5) if ((top ushr i) and 1 != 0) checksum = checksum xor GENERATOR[i]
        }
        return checksum
    }

    private fun hrpExpand(hrp: String): List<Int> = hrp.map { it.code ushr 5 } + 0 + hrp.map { it.code and 31 }

    private fun convertBits(input: List<Int>, from: Int, to: Int, pad: Boolean): List<Int>? {
        var acc = 0
        var bits = 0
        val maxv = (1 shl to) - 1
        val out = ArrayList<Int>()
        for (value in input) {
            if (value ushr from != 0) return null
            acc = (acc shl from) or value
            bits += from
            while (bits >= to) {
                bits -= to
                out += (acc ushr bits) and maxv
            }
        }
        if (pad) {
            if (bits > 0) out += (acc shl (to - bits)) and maxv
        } else if (bits >= from || ((acc shl (to - bits)) and maxv) != 0) {
            return null
        }
        return out
    }

    fun encode(hrp: String, data: ByteArray): String {
        val values = convertBits(data.map { it.toInt() and 0xff }, 8, 5, true)!!
        val polymod = polymod(hrpExpand(hrp) + values + List(6) { 0 }) xor 1
        val checksum = List(6) { i -> (polymod ushr (5 * (5 - i))) and 31 }
        return hrp + "1" + (values + checksum).map { CHARSET[it] }.joinToString("")
    }

    /** Teil vor der „1“ und Daten, oder null bei falscher Prüfsumme oder gemischter Schreibweise. */
    fun decode(text: String): Pair<String, ByteArray>? {
        if (text.any { it.code < 33 || it.code > 126 }) return null
        val lower = text.lowercase()
        if (text != lower && text != text.uppercase()) return null
        val separator = lower.lastIndexOf('1')
        if (separator < 1 || separator + 7 > lower.length) return null
        val hrp = lower.substring(0, separator)
        val values = lower.substring(separator + 1).map { c -> CHARSET.indexOf(c).takeIf { it >= 0 } ?: return null }
        if (polymod(hrpExpand(hrp) + values) != 1) return null
        val bytes = convertBits(values.dropLast(6), 5, 8, false) ?: return null
        return hrp to ByteArray(bytes.size) { bytes[it].toByte() }
    }
}
