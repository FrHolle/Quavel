package strawberrytag.android.playback

import android.net.Uri
import androidx.annotation.OptIn
import androidx.media3.common.C
import androidx.media3.common.ParserException
import androidx.media3.common.util.UnstableApi
import androidx.media3.decoder.midi.MidiExtractor
import androidx.media3.extractor.DefaultExtractorInput
import androidx.media3.extractor.DefaultExtractorsFactory
import androidx.media3.extractor.Extractor
import androidx.media3.extractor.ExtractorInput
import androidx.media3.extractor.ExtractorOutput
import androidx.media3.extractor.ExtractorsFactory
import androidx.media3.extractor.PositionHolder
import androidx.media3.extractor.SeekMap
import strawberrytag.android.tagging.MidiFile
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream

/** Die Formate von ExoPlayer, dazu MIDI mit bekannter Länge. */
@OptIn(UnstableApi::class)
class MidiExtractors : ExtractorsFactory {
    private val others = DefaultExtractorsFactory()

    override fun createExtractors(): Array<Extractor> = arrayOf<Extractor>(TimedMidiExtractor()) + others.createExtractors()

    override fun createExtractors(uri: Uri, responseHeaders: Map<String, List<String>>): Array<Extractor> =
        arrayOf<Extractor>(TimedMidiExtractor()) + others.createExtractors(uri, responseHeaders)
}

/**
 * Lädt die ganze Datei und gibt [MidiExtractor] die bereinigte Fassung mit festem Tempo, siehe [MidiFile.normalize].
 * Er nennt auch keine Länge, dann gäbe es weder Positionsleiste noch A-B-Schleife; sie kommt deshalb von hier.
 */
@OptIn(UnstableApi::class)
private class TimedMidiExtractor(private val midi: MidiExtractor = MidiExtractor()) : Extractor {
    private var output: ExtractorOutput? = null
    private var seekMap: SeekMap? = null
    private val loading = ByteArrayOutputStream()
    private val buffer = ByteArray(16 * 1024)
    private var normalized: ByteArray? = null
    private var input: ExtractorInput? = null

    override fun sniff(input: ExtractorInput): Boolean = midi.sniff(input)

    override fun init(output: ExtractorOutput) {
        this.output = output
        midi.init(object : ExtractorOutput by output {
            // Erst weitergeben, wenn die Länge bekannt ist.
            override fun seekMap(seekMap: SeekMap) {
                this@TimedMidiExtractor.seekMap = seekMap
            }
        })
    }

    override fun read(input: ExtractorInput, seekPosition: PositionHolder): Int {
        this.input?.let { return midi.read(it, seekPosition) }
        val count = input.read(buffer, 0, buffer.size)
        if (count != C.RESULT_END_OF_INPUT) {
            loading.write(buffer, 0, count)
            if (loading.size() > MidiFile.MAX_SIZE) throw ParserException.createForMalformedContainer("MIDI file too large", null)
            return Extractor.RESULT_CONTINUE
        }
        val data = loading.toByteArray()
        loading.reset()
        val clean = MidiFile.normalize(data) ?: throw ParserException.createForMalformedContainer("Damaged MIDI file", null)
        normalized = clean
        this.input = memoryInput(clean)
        seekMap?.let { output?.seekMap(TimedSeekMap(it, MidiFile.parse(clean)?.lengthUs ?: C.TIME_UNSET)) }
        return Extractor.RESULT_CONTINUE
    }

    override fun seek(position: Long, timeUs: Long) {
        // Solange er noch lädt, fängt auch MidiExtractor beim Springen von vorn an.
        loading.reset()
        val data = normalized
        if (data != null && (input?.position ?: 0) < data.size) input = memoryInput(data)
        midi.seek(position, timeUs)
    }

    override fun release() = midi.release()

    private fun memoryInput(data: ByteArray): ExtractorInput {
        val stream = ByteArrayInputStream(data)
        return DefaultExtractorInput({ target, offset, length -> stream.read(target, offset, length) }, 0, data.size.toLong())
    }
}

@OptIn(UnstableApi::class)
private class TimedSeekMap(private val map: SeekMap, private val lengthUs: Long) : SeekMap {
    override fun isSeekable(): Boolean = map.isSeekable
    override fun getDurationUs(): Long = lengthUs
    override fun getSeekPoints(timeUs: Long): SeekMap.SeekPoints = map.getSeekPoints(timeUs)
}
