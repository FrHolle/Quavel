package strawberrytag.android.analyzer

import android.content.Context
import androidx.annotation.OptIn
import androidx.media3.common.C
import androidx.media3.common.Format
import androidx.media3.common.MimeTypes
import androidx.media3.common.util.UnstableApi
import androidx.media3.exoplayer.DefaultRenderersFactory
import androidx.media3.exoplayer.audio.AudioSink
import androidx.media3.exoplayer.audio.DefaultAudioSink
import androidx.media3.exoplayer.audio.ForwardingAudioSink
import strawberrytag.android.playback.ReplayGainProcessor
import strawberrytag.android.playback.ReplayGainSink
import java.nio.ByteBuffer

/** Verbindet die Tonausgabe des Dienstes mit der Anzeige im Player; ohne offene Anzeige wird nichts mitgeschrieben. */
object AnalyzerTap {
    private var users = 0

    @Volatile
    internal var history: AudioHistory? = null
        private set

    internal val clock = AudibleClock()

    /** Auf dem Hauptthread; zu jedem Aufruf gehört ein [close]. */
    fun open() {
        if (users++ > 0) return
        clock.clear()
        history = AudioHistory()
    }

    fun close() {
        if (--users == 0) history = null
    }

    /** Füllt [out] mit dem gerade hörbaren Ton und nennt die Abtastrate; 0, wenn es dafür keine Daten gibt. */
    fun audible(out: FloatArray): Int {
        val position = clock.at(System.nanoTime()) ?: return 0
        return history?.window(position, out) ?: 0
    }
}

/** Die üblichen Renderer, ihre Tondaten kommen aber auch bei [AnalyzerTap] vorbei, danach gleicht [ReplayGainProcessor] die Lautstärke an. */
@OptIn(UnstableApi::class)
class AnalyzerRenderersFactory(context: Context) : DefaultRenderersFactory(context) {
    override fun buildAudioSink(context: Context, enableFloatOutput: Boolean, enableAudioOutputPlaybackParams: Boolean): AudioSink {
        val gain = ReplayGainProcessor()
        val sink = DefaultAudioSink.Builder(context)
            .setEnableFloatOutput(enableFloatOutput)
            .setEnableAudioOutputPlaybackParameters(enableAudioOutputPlaybackParams)
            .setAudioProcessors(arrayOf(gain))
            .build()
        return AnalyzerSink(ReplayGainSink(sink, gain))
    }
}

/**
 * Liest an der Tonausgabe mit, ohne etwas zu ändern. Daten und hörbare Stelle stehen hier in derselben Zeitrechnung,
 * der des Titels: Puffer der Ausgabe und Geschwindigkeit sind in [getCurrentPositionUs] schon eingerechnet.
 */
@OptIn(UnstableApi::class)
private class AnalyzerSink(sink: AudioSink) : ForwardingAudioSink(sink) {
    private var format: SampleFormat? = null
    private var channels = 0
    private var sampleRate = 0

    /** Von der Ausgabe noch nicht ganz angenommen, kommt also noch einmal. */
    private var pending: ByteBuffer? = null

    override fun configure(audioSinkConfig: AudioSink.AudioSinkConfig) {
        super.configure(audioSinkConfig)
        val input = audioSinkConfig.format
        format = sampleFormat(input)
        channels = input.channelCount
        sampleRate = input.sampleRate
    }

    override fun handleBuffer(buffer: ByteBuffer, presentationTimeUs: Long, encodedAccessUnitCount: Int): Boolean {
        if (buffer !== pending) {
            format?.let { AnalyzerTap.history?.append(buffer, presentationTimeUs, it, channels, sampleRate) }
        }
        pending = buffer
        val handled = super.handleBuffer(buffer, presentationTimeUs, encodedAccessUnitCount)
        if (handled) pending = null
        return handled
    }

    override fun getCurrentPositionUs(sourceEnded: Boolean): Long {
        val position = super.getCurrentPositionUs(sourceEnded)
        if (AnalyzerTap.history != null && position != AudioSink.CURRENT_POSITION_NOT_SET) {
            AnalyzerTap.clock.set(position, System.nanoTime(), playbackParameters.speed)
        }
        return position
    }

    override fun flush() {
        super.flush()
        forget()
    }

    override fun reset() {
        super.reset()
        forget()
    }

    private fun forget() {
        pending = null
        AnalyzerTap.history?.clear()
        AnalyzerTap.clock.clear()
    }

    private fun sampleFormat(format: Format): SampleFormat? = if (format.sampleMimeType != MimeTypes.AUDIO_RAW) null else when (format.pcmEncoding) {
        C.ENCODING_PCM_16BIT -> SampleFormat.Int16
        C.ENCODING_PCM_24BIT -> SampleFormat.Int24
        C.ENCODING_PCM_32BIT -> SampleFormat.Int32
        C.ENCODING_PCM_FLOAT -> SampleFormat.Float32
        else -> null
    }
}
