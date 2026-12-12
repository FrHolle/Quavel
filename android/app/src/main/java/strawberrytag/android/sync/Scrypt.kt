package strawberrytag.android.sync

import javax.crypto.Mac
import javax.crypto.spec.SecretKeySpec

/** scrypt (RFC 7914) mit PBKDF2-HMAC-SHA256; die Java-Kryptografie bietet scrypt nicht an. */
internal object Scrypt {

    /** Speicherbedarf in Bytes für N = 2^logN und r. */
    fun memoryNeeded(logN: Int, r: Int = 8): Long = 128L * r * (1L shl logN)

    fun derive(password: ByteArray, salt: ByteArray, logN: Int, r: Int = 8, p: Int = 1, length: Int = 32): ByteArray {
        require(logN in 1..30 && r >= 1 && p >= 1)
        val n = 1 shl logN
        val blockInts = 32 * r
        val b = pbkdf2(password, salt, p * 128 * r)
        val v = IntArray(blockInts * n)
        val x = IntArray(blockInts)
        val y = IntArray(blockInts)
        for (i in 0 until p) {
            val offset = i * 128 * r
            for (k in 0 until blockInts) x[k] = le32(b, offset + 4 * k)
            for (k in 0 until n) {
                System.arraycopy(x, 0, v, k * blockInts, blockInts)
                blockMix(x, y, r)
            }
            for (k in 0 until n) {
                val j = x[(2 * r - 1) * 16] and (n - 1)
                val base = j * blockInts
                for (m in 0 until blockInts) x[m] = x[m] xor v[base + m]
                blockMix(x, y, r)
            }
            for (k in 0 until blockInts) putLe32(b, offset + 4 * k, x[k])
        }
        return pbkdf2(password, b, length)
    }

    fun pbkdf2(password: ByteArray, salt: ByteArray, length: Int): ByteArray {
        // Einen leeren Schlüssel nimmt javax.crypto nicht; HMAC füllt den Schlüssel ohnehin mit Nullen auf.
        val mac = Mac.getInstance("HmacSHA256").apply { init(SecretKeySpec(if (password.isEmpty()) ByteArray(1) else password, "HmacSHA256")) }
        val out = ByteArray(length)
        var block = 1
        var position = 0
        while (position < length) {
            mac.update(salt)
            mac.update(byteArrayOf((block ushr 24).toByte(), (block ushr 16).toByte(), (block ushr 8).toByte(), block.toByte()))
            val u = mac.doFinal()
            val size = minOf(u.size, length - position)
            System.arraycopy(u, 0, out, position, size)
            position += size
            block++
        }
        return out
    }

    private fun blockMix(b: IntArray, y: IntArray, r: Int) {
        val x = IntArray(16)
        System.arraycopy(b, (2 * r - 1) * 16, x, 0, 16)
        for (i in 0 until 2 * r) {
            for (k in 0 until 16) x[k] = x[k] xor b[i * 16 + k]
            salsa8(x)
            System.arraycopy(x, 0, y, i * 16, 16)
        }
        for (i in 0 until r) {
            System.arraycopy(y, (2 * i) * 16, b, i * 16, 16)
            System.arraycopy(y, (2 * i + 1) * 16, b, (r + i) * 16, 16)
        }
    }

    private fun salsa8(b: IntArray) {
        val x = b.copyOf()
        repeat(4) {
            x[4] = x[4] xor Integer.rotateLeft(x[0] + x[12], 7); x[8] = x[8] xor Integer.rotateLeft(x[4] + x[0], 9)
            x[12] = x[12] xor Integer.rotateLeft(x[8] + x[4], 13); x[0] = x[0] xor Integer.rotateLeft(x[12] + x[8], 18)
            x[9] = x[9] xor Integer.rotateLeft(x[5] + x[1], 7); x[13] = x[13] xor Integer.rotateLeft(x[9] + x[5], 9)
            x[1] = x[1] xor Integer.rotateLeft(x[13] + x[9], 13); x[5] = x[5] xor Integer.rotateLeft(x[1] + x[13], 18)
            x[14] = x[14] xor Integer.rotateLeft(x[10] + x[6], 7); x[2] = x[2] xor Integer.rotateLeft(x[14] + x[10], 9)
            x[6] = x[6] xor Integer.rotateLeft(x[2] + x[14], 13); x[10] = x[10] xor Integer.rotateLeft(x[6] + x[2], 18)
            x[3] = x[3] xor Integer.rotateLeft(x[15] + x[11], 7); x[7] = x[7] xor Integer.rotateLeft(x[3] + x[15], 9)
            x[11] = x[11] xor Integer.rotateLeft(x[7] + x[3], 13); x[15] = x[15] xor Integer.rotateLeft(x[11] + x[7], 18)
            x[1] = x[1] xor Integer.rotateLeft(x[0] + x[3], 7); x[2] = x[2] xor Integer.rotateLeft(x[1] + x[0], 9)
            x[3] = x[3] xor Integer.rotateLeft(x[2] + x[1], 13); x[0] = x[0] xor Integer.rotateLeft(x[3] + x[2], 18)
            x[6] = x[6] xor Integer.rotateLeft(x[5] + x[4], 7); x[7] = x[7] xor Integer.rotateLeft(x[6] + x[5], 9)
            x[4] = x[4] xor Integer.rotateLeft(x[7] + x[6], 13); x[5] = x[5] xor Integer.rotateLeft(x[4] + x[7], 18)
            x[11] = x[11] xor Integer.rotateLeft(x[10] + x[9], 7); x[8] = x[8] xor Integer.rotateLeft(x[11] + x[10], 9)
            x[9] = x[9] xor Integer.rotateLeft(x[8] + x[11], 13); x[10] = x[10] xor Integer.rotateLeft(x[9] + x[8], 18)
            x[12] = x[12] xor Integer.rotateLeft(x[15] + x[14], 7); x[13] = x[13] xor Integer.rotateLeft(x[12] + x[15], 9)
            x[14] = x[14] xor Integer.rotateLeft(x[13] + x[12], 13); x[15] = x[15] xor Integer.rotateLeft(x[14] + x[13], 18)
        }
        for (i in 0 until 16) b[i] += x[i]
    }

    private fun le32(b: ByteArray, o: Int): Int =
        (b[o].toInt() and 0xff) or ((b[o + 1].toInt() and 0xff) shl 8) or ((b[o + 2].toInt() and 0xff) shl 16) or ((b[o + 3].toInt() and 0xff) shl 24)

    private fun putLe32(b: ByteArray, o: Int, v: Int) {
        b[o] = v.toByte(); b[o + 1] = (v ushr 8).toByte(); b[o + 2] = (v ushr 16).toByte(); b[o + 3] = (v ushr 24).toByte()
    }
}
