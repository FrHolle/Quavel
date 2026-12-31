package strawberrytag.android.playback

import android.content.Context
import androidx.annotation.OptIn
import androidx.core.content.edit
import androidx.media3.common.C
import androidx.media3.common.Metadata
import androidx.media3.common.audio.AudioProcessor
import androidx.media3.common.audio.BaseAudioProcessor
import androidx.media3.common.util.UnstableApi
import androidx.media3.exoplayer.audio.AudioSink
import androidx.media3.exoplayer.audio.ForwardingAudioSink
import androidx.media3.extractor.metadata.id3.InternalFrame
import androidx.media3.extractor.metadata.id3.TextInformationFrame
import androidx.media3.extractor.metadata.vorbis.VorbisComment
import java.nio.ByteBuffer
import kotlin.math.abs
import kotlin.math.pow
import kotlin.math.roundToInt

/** Welche Werte die Lautstärke angleichen. */
enum class ReplayGainMode(val key: String) {
    Off("off"), Track("track"), Album("album");

    companion object {
        fun stored(key: String?): ReplayGainMode = entries.firstOrNull { it.key == key } ?: Off
    }
}

/** Einstellungen zum Lautstärkeangleich; sie wirken auch auf den laufenden Titel. */
object ReplayGainSettings {
    const val KEY_MODE = "replay_gain"
    const val KEY_PREAMP = "replay_gain_preamp"

    /** Wählbare Vorverstärkung in dB. */
    val PREAMPS = listOf(-6, -3, 0, 3, 6)

    @Volatile
    var mode = ReplayGainMode.Off
        private set

    @Volatile
    var preampDb = 0
        private set

    private fun prefs(context: Context) = context.getSharedPreferences("strawberrytag", Context.MODE_PRIVATE)

    fun load(context: Context) {
        val sp = prefs(context)
        mode = ReplayGainMode.stored(sp.getString(KEY_MODE, null))
        preampDb = sp.getInt(KEY_PREAMP, 0).takeIf { it in PREAMPS } ?: 0
    }

    fun setMode(context: Context, value: ReplayGainMode) {
        mode = value
        prefs(context).edit { putString(KEY_MODE, value.key) }
    }

    fun setPreamp(context: Context, db: Int) {
        preampDb = db
        prefs(context).edit { putInt(KEY_PREAMP, db) }
    }
}

/** Angaben aus den Tags eines Titels: Verstärkung in dB, Spitzenwert mit 1 = Vollaussteuerung. */
data class ReplayGain(val trackDb: Float?, val trackPeak: Float?, val albumDb: Float?, val albumPeak: Float?) {

    /**
     * Faktor für die Tonwerte. Fehlt der gewünschte Wert, gilt der andere, fehlen beide, bleibt der Titel unverändert.
     * Lauter wird es nur so weit, wie der Spitzenwert es ohne Übersteuern zulässt, ohne Spitzenwert gar nicht.
     */
    fun factor(mode: ReplayGainMode, preampDb: Int): Float {
        val track = trackDb?.let { it to trackPeak }
        val album = albumDb?.let { it to albumPeak }
        val (db, peak) = when (mode) {
            ReplayGainMode.Off -> null
            ReplayGainMode.Track -> track ?: album
            ReplayGainMode.Album -> album ?: track
        } ?: return 1f
        return minOf(10f.pow((db + preampDb) / 20f), if (peak != null) 1f / peak else 1f)
    }

    companion object {
        private val UNIT = Regex("""\s*(dB|LUFS|LU)$""", RegexOption.IGNORE_CASE)

        private fun number(text: String?): Float? = text?.trim()?.replace(UNIT, "")?.replace(',', '.')?.toFloatOrNull()?.takeIf { it.isFinite() }

        /** Größere Werte sind Unsinn und würden den Titel stumm schalten. */
        private fun gain(text: String?): Float? = number(text)?.takeIf { abs(it) <= 60 }

        private fun peak(text: String?): Float? = number(text)?.takeIf { it > 0.0001f && it <= 16 }

        /** Opus: ganze Zahl in 1/256 dB, bezogen auf −23 LUFS statt −18 LUFS wie bei ReplayGain (wie am Desktop). */
        private fun r128(text: String?): Float? = text?.trim()?.toIntOrNull()?.takeIf { it in -32768..32767 }?.let { it / 256f + 5 }?.takeIf { abs(it) <= 60 }

        /** Aus Feldern mit kleingeschriebenen Namen; null, wenn keine Verstärkung angegeben ist. */
        fun of(fields: Map<String, String>): ReplayGain? = ReplayGain(
            trackDb = r128(fields["r128_track_gain"]) ?: gain(fields["replaygain_track_gain"]),
            trackPeak = peak(fields["replaygain_track_peak"]),
            albumDb = r128(fields["r128_album_gain"]) ?: gain(fields["replaygain_album_gain"]),
            albumPeak = peak(fields["replaygain_album_peak"]),
        ).takeIf { it.trackDb != null || it.albumDb != null }

        /** Aus den Tags, die der Player beim Öffnen der Datei ohnehin liest: ID3 (TXXX), MP4 und Vorbis Comments. */
        @OptIn(UnstableApi::class)
        fun of(metadata: Metadata?): ReplayGain? {
            if (metadata == null) return null
            val fields = HashMap<String, String>()
            for (i in 0 until metadata.length()) {
                val (name, value) = when (val entry = metadata.get(i)) {
                    is VorbisComment -> entry.key to entry.value
                    is TextInformationFrame -> (entry.description ?: continue) to (entry.values.firstOrNull() ?: continue)
                    is InternalFrame -> entry.description to entry.text
                    else -> continue
                }
                fields.putIfAbsent(name.lowercase(), value)
            }
            return of(fields)
        }
    }
}

/**
 * Wendet den Lautstärkeangleich auf die Tonwerte an. Als Teil der Tonausgabe, nicht über die Lautstärke des Players:
 * So wechselt der Wert genau an der Grenze zwischen zwei Titeln, auch bei nahtlosem Übergang.
 */
@OptIn(UnstableApi::class)
class ReplayGainProcessor : BaseAudioProcessor() {
    /** Für den Titel, der als Nächstes eingerichtet wird. */
    var next: ReplayGain? = null

    private var pending: ReplayGain? = null
    private var current: ReplayGain? = null

    override fun onConfigure(inputAudioFormat: AudioProcessor.AudioFormat): AudioProcessor.AudioFormat {
        pending = next
        // Die Tonausgabe wandelt vorher alles in 16 Bit um.
        return if (pending == null || inputAudioFormat.encoding != C.ENCODING_PCM_16BIT) AudioProcessor.AudioFormat.NOT_SET else inputAudioFormat
    }

    /** Erst jetzt ist der vorige Titel ganz durch. */
    override fun onFlush(streamMetadata: AudioProcessor.StreamMetadata) {
        current = pending
    }

    override fun onReset() {
        next = null
        pending = null
        current = null
    }

    override fun queueInput(inputBuffer: ByteBuffer) {
        val size = inputBuffer.remaining()
        if (size == 0) return
        val out = replaceOutputBuffer(size)
        val factor = current?.factor(ReplayGainSettings.mode, ReplayGainSettings.preampDb) ?: 1f
        if (factor == 1f) {
            out.put(inputBuffer)
        } else {
            while (inputBuffer.remaining() >= 2) {
                out.putShort((inputBuffer.short * factor).roundToInt().coerceIn(-32768, 32767).toShort())
            }
        }
        out.flip()
    }
}

/** Gibt [processor] zu jedem Titel dessen Angaben, bevor die Tonausgabe sich darauf einstellt. */
@OptIn(UnstableApi::class)
class ReplayGainSink(sink: AudioSink, private val processor: ReplayGainProcessor) : ForwardingAudioSink(sink) {
    override fun configure(audioSinkConfig: AudioSink.AudioSinkConfig) {
        processor.next = ReplayGain.of(audioSinkConfig.format.metadata)
        super.configure(audioSinkConfig)
    }
}
