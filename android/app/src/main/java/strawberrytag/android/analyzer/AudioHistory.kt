package strawberrytag.android.analyzer

import java.nio.ByteBuffer
import java.nio.ByteOrder

/** Zahlenformate der Tondaten, alle Little Endian. */
enum class SampleFormat(val bytes: Int) { Int16(2), Int24(3), Int32(4), Float32(4) }

/**
 * Die zuletzt an die Tonausgabe übergebenen Tondaten in Mono, mit der Stelle im Titel. Die Ausgabe bekommt die Daten
 * früher, als sie zu hören sind; deshalb fragt die Anzeige mit [window] nach der gerade hörbaren Stelle.
 * Schreiben und Lesen dürfen in verschiedenen Threads laufen.
 */
class AudioHistory(private val capacity: Int = DEFAULT_CAPACITY) {
    private class Block(val startUs: Long, val first: Long, val count: Int, val rate: Int)

    private val samples = FloatArray(capacity)
    private val blocks = ArrayDeque<Block>()
    private var written = 0L

    /** Übernimmt den Inhalt von [buffer], ohne dessen Position zu ändern. */
    @Synchronized
    fun append(buffer: ByteBuffer, startUs: Long, format: SampleFormat, channels: Int, sampleRate: Int) {
        if (channels <= 0 || sampleRate <= 0) return
        val data = buffer.duplicate().order(ByteOrder.LITTLE_ENDIAN)
        val frames = data.remaining() / (format.bytes * channels)
        if (frames == 0) return
        // Hohe Abtastraten zusammenfassen: Für die Anzeige reichen 48 kHz.
        val group = (sampleRate + MAX_RATE - 1) / MAX_RATE
        val first = written
        var frame = 0
        while (frame < frames) {
            val size = minOf(group, frames - frame)
            var sum = 0f
            repeat(size * channels) { sum += data.next(format) }
            samples[(written % capacity).toInt()] = sum / (size * channels)
            written++
            frame += size
        }
        blocks.addLast(Block(startUs, first, (written - first).toInt(), sampleRate / group))
        while (blocks.first().let { it.first + it.count } <= written - capacity) blocks.removeFirst()
    }

    /** Nach einem Sprung: Was noch in der Ausgabe war, wird nicht mehr gespielt. */
    @Synchronized
    fun clear() {
        blocks.clear()
        written = 0
    }

    /** Füllt [out] mit den Tondaten rund um [timeUs] und nennt ihre Abtastrate; 0, wenn es für die Stelle keine gibt. */
    @Synchronized
    fun window(timeUs: Long, out: FloatArray): Int {
        val block = blocks.lastOrNull { it.startUs <= timeUs } ?: return 0
        val offset = (timeUs - block.startUs) * block.rate / 1_000_000
        if (offset > block.count + block.rate * MAX_GAP_MS / 1000) return 0
        val end = minOf(block.first + offset + out.size / 2, written)
        val oldest = maxOf(0L, written - capacity)
        for (i in out.indices) {
            val index = end - out.size + i
            out[i] = if (index >= oldest) samples[(index % capacity).toInt()] else 0f
        }
        return block.rate
    }

    private fun ByteBuffer.next(format: SampleFormat): Float = when (format) {
        SampleFormat.Int16 -> getShort() / 32768f
        SampleFormat.Int24 -> ((get().toInt() and 0xFF) or ((get().toInt() and 0xFF) shl 8) or (get().toInt() shl 16)) / 8388608f
        SampleFormat.Int32 -> getInt() / 2147483648f
        SampleFormat.Float32 -> getFloat()
    }

    companion object {
        /** Über 5 Sekunden bei 48 kHz: Bei vierfacher Geschwindigkeit liegen in der Ausgabe bis zu 3 Sekunden des Titels. */
        const val DEFAULT_CAPACITY = 1 shl 18
        private const val MAX_RATE = 48_000
        private const val MAX_GAP_MS = 200
    }
}

/** Die hörbare Stelle, zwischen zwei Meldungen der Tonausgabe weitergerechnet. */
class AudibleClock {
    private class Mark(val positionUs: Long, val atNs: Long, val speed: Float)

    @Volatile
    private var mark: Mark? = null

    fun set(positionUs: Long, nowNs: Long, speed: Float) {
        mark = Mark(positionUs, nowNs, speed)
    }

    fun clear() {
        mark = null
    }

    /** null, solange nichts gemeldet ist. Ohne neue Meldung bleibt die Stelle nach kurzer Zeit stehen. */
    fun at(nowNs: Long): Long? = mark?.let {
        it.positionUs + ((nowNs - it.atNs).coerceIn(0, MAX_AHEAD_NS) / 1000 * it.speed.toDouble()).toLong()
    }

    private companion object {
        const val MAX_AHEAD_NS = 250_000_000L
    }
}
