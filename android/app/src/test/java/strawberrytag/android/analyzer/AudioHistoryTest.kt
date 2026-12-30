package strawberrytag.android.analyzer

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test
import java.nio.ByteBuffer
import java.nio.ByteOrder

class AudioHistoryTest {
    private fun shorts(values: List<Int>): ByteBuffer = ByteBuffer.allocate(values.size * 2).order(ByteOrder.LITTLE_ENDIAN).apply {
        values.forEach { putShort(it.toShort()) }
        flip()
    }

    /** Ein Block mit durchgehend demselben Wert. */
    private fun AudioHistory.block(value: Int, startMs: Long, ms: Int, rate: Int = 1000) =
        append(shorts(List(ms * rate / 1000) { value }), startMs * 1000, SampleFormat.Int16, 1, rate)

    @Test
    fun givesTheAudiblePartNotTheNewest() {
        val history = AudioHistory(4096)
        history.block(8192, 0, 500)
        history.block(16384, 500, 500)
        val out = FloatArray(16)
        assertEquals(1000, history.window(250_000, out))
        assertArrayEquals(FloatArray(16) { 0.25f }, out, 0f)
        assertEquals(1000, history.window(750_000, out))
        assertArrayEquals(FloatArray(16) { 0.5f }, out, 0f)
    }

    @Test
    fun windowIsCenteredOnTheAudiblePosition() {
        val history = AudioHistory(64)
        history.append(shorts(List(20) { it * 1024 }), 0, SampleFormat.Int16, 1, 1000)
        val out = FloatArray(4)
        history.window(10_000, out)
        assertArrayEquals(floatArrayOf(8 / 32f, 9 / 32f, 10 / 32f, 11 / 32f), out, 0f)
    }

    @Test
    fun nothingBeforeTheFirstOrLongAfterTheLastData() {
        val history = AudioHistory(4096)
        val out = FloatArray(16)
        assertEquals(0, history.window(0, out))
        history.block(1, 1000, 100)
        assertEquals(0, history.window(900_000, out))
        assertEquals(1000, history.window(1_150_000, out))
        assertEquals(0, history.window(1_500_000, out))
    }

    @Test
    fun clearForgetsEverything() {
        val history = AudioHistory(4096)
        history.block(1, 0, 100)
        history.clear()
        assertEquals(0, history.window(50_000, FloatArray(16)))
    }

    @Test
    fun oldDataIsOverwritten() {
        val history = AudioHistory(100)
        repeat(10) { history.block((it + 1) * 1024, it * 50L, 50) }
        val out = FloatArray(10)
        assertEquals(0, history.window(20_000, out))
        assertEquals(1000, history.window(475_000, out))
        assertArrayEquals(FloatArray(10) { 10 / 32f }, out, 0f)
    }

    @Test
    fun mixesChannelsAndLeavesTheBufferAlone() {
        val history = AudioHistory(64)
        val buffer = shorts(List(16) { if (it % 2 == 0) 16384 else 0 })
        history.append(buffer, 0, SampleFormat.Int16, 2, 1000)
        assertEquals(0, buffer.position())
        val out = FloatArray(4)
        history.window(4000, out)
        assertArrayEquals(FloatArray(4) { 0.25f }, out, 0f)
    }

    @Test
    fun highSampleRatesAreReduced() {
        val history = AudioHistory()
        history.append(shorts(List(19_200) { 8192 }), 0, SampleFormat.Int16, 1, 192_000)
        val out = FloatArray(64)
        assertEquals(48_000, history.window(50_000, out))
        assertArrayEquals(FloatArray(64) { 0.25f }, out, 0f)
    }

    @Test
    fun readsAllFormats() {
        fun first(format: SampleFormat, vararg bytes: Int): Float {
            val history = AudioHistory(8)
            history.append(ByteBuffer.wrap(ByteArray(bytes.size) { bytes[it].toByte() }), 0, format, 1, 1000)
            return FloatArray(2).also { history.window(0, it) }[1]
        }
        assertEquals(-0.5f, first(SampleFormat.Int16, 0x00, 0xC0), 0f)
        assertEquals(-0.5f, first(SampleFormat.Int24, 0x00, 0x00, 0xC0), 0f)
        assertEquals(0.5f, first(SampleFormat.Int24, 0x00, 0x00, 0x40), 0f)
        assertEquals(-0.5f, first(SampleFormat.Int32, 0x00, 0x00, 0x00, 0xC0), 0f)
        assertEquals(0.5f, first(SampleFormat.Float32, 0x00, 0x00, 0x00, 0x3F), 0f)
    }

    @Test
    fun clockFollowsTheSpeedAndStopsWithoutNews() {
        val clock = AudibleClock()
        assertNull(clock.at(0))
        clock.set(1_000_000, 0, 2f)
        assertEquals(1_200_000L, clock.at(100_000_000))
        assertEquals(1_500_000L, clock.at(10_000_000_000))
        clock.clear()
        assertNull(clock.at(0))
    }
}
