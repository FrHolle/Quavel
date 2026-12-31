package strawberrytag.android.playback

import androidx.media3.common.C
import androidx.media3.common.Metadata
import androidx.media3.common.audio.AudioProcessor
import androidx.media3.extractor.metadata.id3.InternalFrame
import androidx.media3.extractor.metadata.id3.TextInformationFrame
import androidx.media3.extractor.metadata.vorbis.VorbisComment
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.nio.ByteBuffer
import java.nio.ByteOrder

class ReplayGainTest {
    private val gain = ReplayGain(trackDb = -6.0206f, trackPeak = 1f, albumDb = -12.0412f, albumPeak = 1f)

    @Test fun valuesAreReadWithAndWithoutUnit() {
        assertEquals(ReplayGain(-7.03f, 0.98f, 1.2f, null), ReplayGain.of(mapOf(
            "replaygain_track_gain" to "-7.03 dB", "replaygain_track_peak" to "0.98", "replaygain_album_gain" to "+1,2")))
        assertNull(ReplayGain.of(mapOf("replaygain_track_gain" to "laut", "replaygain_track_peak" to "1.0")))
        assertNull(ReplayGain.of(mapOf("replaygain_track_gain" to "-900 dB")))
        assertNull(ReplayGain.of(mapOf("replaygain_track_gain" to "NaN")))
    }

    @Test fun opusUsesItsOwnReference() = assertEquals(ReplayGain(-5f, null, 5f, null), ReplayGain.of(mapOf("r128_track_gain" to "-2560", "r128_album_gain" to "0")))

    @Test fun allTagFormatsAreKnown() {
        val expected = ReplayGain(-3f, null, null, null)
        assertEquals(expected, ReplayGain.of(Metadata(VorbisComment("REPLAYGAIN_TRACK_GAIN", "-3 dB"))))
        assertEquals(expected, ReplayGain.of(Metadata(TextInformationFrame("TIT2", null, listOf("Titel")), TextInformationFrame("TXXX", "replaygain_track_gain", listOf("-3 dB")))))
        assertEquals(expected, ReplayGain.of(Metadata(InternalFrame("com.apple.iTunes", "replaygain_track_gain", "-3 dB"))))
        assertNull(ReplayGain.of(null as Metadata?))
    }

    @Test fun modeChoosesTheValue() {
        assertEquals(1f, gain.factor(ReplayGainMode.Off, 6), 0f)
        assertEquals(0.5f, gain.factor(ReplayGainMode.Track, 0), 0.001f)
        assertEquals(0.25f, gain.factor(ReplayGainMode.Album, 0), 0.001f)
        assertEquals(0.5f, gain.copy(albumDb = null).factor(ReplayGainMode.Album, 0), 0.001f)
    }

    @Test fun neverLouderThanThePeakAllows() {
        assertEquals(1.25f, ReplayGain(12f, 0.8f, null, null).factor(ReplayGainMode.Track, 6), 0.001f)
        assertEquals(1f, ReplayGain(12f, null, null, null).factor(ReplayGainMode.Track, 0), 0f)
        assertEquals(1.4125f, ReplayGain(0f, 0.1f, null, null).factor(ReplayGainMode.Track, 3), 0.001f)
    }

    @Test fun theNextTrackStartsWithItsOwnValue() {
        val processor = ReplayGainProcessor()
        val format = AudioProcessor.AudioFormat(44100, 2, C.ENCODING_PCM_16BIT)
        fun process(vararg samples: Short): List<Short> {
            val input = ByteBuffer.allocateDirect(samples.size * 2).order(ByteOrder.nativeOrder())
            samples.forEach(input::putShort)
            input.flip()
            processor.queueInput(input)
            assertEquals(0, input.remaining())
            val out = processor.output
            return List(out.remaining() / 2) { out.short }
        }
        val mode = ReplayGainSettings::class.java.getDeclaredField("mode").apply { isAccessible = true }
        mode.set(ReplayGainSettings, ReplayGainMode.Track)
        try {
            processor.next = gain
            processor.configure(format)
            processor.flush(AudioProcessor.StreamMetadata.DEFAULT)
            assertTrue(processor.isActive)
            assertEquals(listOf<Short>(500, -16384), process(1000, -32768))
            // Der nächste Titel ist schon angekündigt, der laufende behält seinen Wert.
            processor.next = gain.copy(trackDb = -12.0412f)
            processor.configure(format)
            assertEquals(listOf<Short>(500), process(1000))
            processor.flush(AudioProcessor.StreamMetadata.DEFAULT)
            assertEquals(listOf<Short>(250), process(1000))
            // Ausschalten wirkt sofort.
            mode.set(ReplayGainSettings, ReplayGainMode.Off)
            assertEquals(listOf<Short>(1000), process(1000))
        } finally {
            mode.set(ReplayGainSettings, ReplayGainMode.Off)
        }
        processor.next = null
        processor.configure(format)
        assertFalse(processor.isActive)
    }
}
