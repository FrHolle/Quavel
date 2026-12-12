package strawberrytag.android.tagging

import android.content.Context
import android.media.AudioFormat
import android.media.MediaCodec
import android.media.MediaExtractor
import android.media.MediaFormat
import android.net.Uri
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.withContext
import java.nio.ByteOrder
import kotlin.coroutines.coroutineContext

/** Fingerabdruck einer Datei und ihre Länge in Sekunden, für AcoustID. */
data class AudioFingerprint(val fingerprint: String, val durationSecs: Int)

/**
 * Dekodiert den Anfang einer Datei mit MediaCodec (wie fpcalc die ersten 120 s), mischt auf Mono,
 * rechnet auf 11025 Hz um und berechnet den Chromaprint-Fingerabdruck. Alles bleibt auf dem Gerät.
 */
object Fingerprinter {
    private const val MAX_SECONDS = 120
    private const val TIMEOUT_US = 10_000L

    suspend fun compute(context: Context, uri: Uri, durationMs: Long): AudioFingerprint? = withContext(Dispatchers.Default) {
        val extractor = MediaExtractor()
        var codec: MediaCodec? = null
        try {
            extractor.setDataSource(context, uri, null)
            val track = (0 until extractor.trackCount).firstOrNull {
                extractor.getTrackFormat(it).getString(MediaFormat.KEY_MIME)?.startsWith("audio/") == true
            } ?: return@withContext null
            extractor.selectTrack(track)
            val format = extractor.getTrackFormat(track)
            val mime = format.getString(MediaFormat.KEY_MIME)!!
            val c = MediaCodec.createDecoderByType(mime).also { codec = it }
            c.configure(format, null, null, 0)
            c.start()

            var channels = format.getInteger(MediaFormat.KEY_CHANNEL_COUNT)
            var rate = format.getInteger(MediaFormat.KEY_SAMPLE_RATE)
            var isFloat = false
            var resampler = Resampler(rate)
            val chromaprint = Chromaprint()
            var monoSamples = 0L
            var inputDone = false
            val info = MediaCodec.BufferInfo()

            while (monoSamples < MAX_SECONDS.toLong() * rate) {
                coroutineContext.ensureActive()
                if (!inputDone) {
                    val inIndex = c.dequeueInputBuffer(TIMEOUT_US)
                    if (inIndex >= 0) {
                        val buf = c.getInputBuffer(inIndex)!!
                        val size = extractor.readSampleData(buf, 0)
                        if (size < 0) {
                            c.queueInputBuffer(inIndex, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM)
                            inputDone = true
                        } else {
                            c.queueInputBuffer(inIndex, 0, size, extractor.sampleTime, 0)
                            extractor.advance()
                        }
                    }
                }
                val outIndex = c.dequeueOutputBuffer(info, TIMEOUT_US)
                when {
                    outIndex == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED -> {
                        val f = c.outputFormat
                        channels = f.getInteger(MediaFormat.KEY_CHANNEL_COUNT)
                        val newRate = f.getInteger(MediaFormat.KEY_SAMPLE_RATE)
                        if (newRate != rate) { rate = newRate; resampler = Resampler(rate) }
                        isFloat = f.containsKey(MediaFormat.KEY_PCM_ENCODING) && f.getInteger(MediaFormat.KEY_PCM_ENCODING) == AudioFormat.ENCODING_PCM_FLOAT
                    }
                    outIndex >= 0 -> {
                        val out = c.getOutputBuffer(outIndex)!!.order(ByteOrder.nativeOrder())
                        out.position(info.offset); out.limit(info.offset + info.size)
                        val mono = if (isFloat) {
                            val fb = out.asFloatBuffer()
                            ShortArray(fb.remaining() / channels) { i ->
                                var s = 0f
                                for (ch in 0 until channels) s += fb.get(i * channels + ch)
                                (s / channels * 32767f).toInt().coerceIn(-32768, 32767).toShort()
                            }
                        } else {
                            val sb = out.asShortBuffer()
                            ShortArray(sb.remaining() / channels) { i ->
                                var s = 0
                                for (ch in 0 until channels) s += sb.get(i * channels + ch)
                                (s / channels).toShort()
                            }
                        }
                        c.releaseOutputBuffer(outIndex, false)
                        monoSamples += mono.size
                        chromaprint.feed(resampler.process(mono))
                        if (info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0) break
                    }
                }
            }
            val raw = chromaprint.raw()
            if (raw.isEmpty()) null
            else AudioFingerprint(Chromaprint.encode(raw), ((if (durationMs > 0) durationMs else monoSamples * 1000 / rate) / 1000).toInt().coerceAtLeast(1))
        } finally {
            runCatching { codec?.stop() }
            runCatching { codec?.release() }
            extractor.release()
        }
    }
}
