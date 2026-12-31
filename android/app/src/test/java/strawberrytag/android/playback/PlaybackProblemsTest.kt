package strawberrytag.android.playback

import androidx.media3.common.PlaybackException
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class PlaybackProblemsTest {
    private fun kind(code: Int, status: Int? = null, server: Boolean = false) = problemKind(code, status, server)

    @Test fun brokenAndMissingFilesAreSkipped() {
        for (code in listOf(
            PlaybackException.ERROR_CODE_IO_FILE_NOT_FOUND, PlaybackException.ERROR_CODE_IO_NO_PERMISSION, PlaybackException.ERROR_CODE_IO_UNSPECIFIED,
            PlaybackException.ERROR_CODE_PARSING_CONTAINER_MALFORMED, PlaybackException.ERROR_CODE_PARSING_CONTAINER_UNSUPPORTED,
            PlaybackException.ERROR_CODE_DECODING_FAILED, PlaybackException.ERROR_CODE_DECODER_INIT_FAILED,
        )) assertEquals(PlaybackException.getErrorCodeName(code), ProblemKind.Track, kind(code))
        assertEquals(ProblemKind.Track, kind(PlaybackException.ERROR_CODE_IO_BAD_HTTP_STATUS, 404, true))
    }

    @Test fun networkAndServerPause() {
        assertEquals(ProblemKind.Network, kind(PlaybackException.ERROR_CODE_IO_NETWORK_CONNECTION_FAILED, server = true))
        assertEquals(ProblemKind.Network, kind(PlaybackException.ERROR_CODE_IO_NETWORK_CONNECTION_TIMEOUT, server = true))
        assertEquals(ProblemKind.Network, kind(PlaybackException.ERROR_CODE_IO_UNSPECIFIED, server = true))
        assertEquals(ProblemKind.Server, kind(PlaybackException.ERROR_CODE_IO_BAD_HTTP_STATUS, 401, true))
        assertEquals(ProblemKind.Other, kind(PlaybackException.ERROR_CODE_AUDIO_TRACK_INIT_FAILED))
    }

    @Test fun onlyTheNetworkIsRetriedForLong() {
        assertTrue(PatientLoading.mayRetry(network = true, httpStatus = null, own = false, errorCount = 15))
        assertFalse(PatientLoading.mayRetry(network = true, httpStatus = null, own = false, errorCount = 16))
        assertFalse(PatientLoading.mayRetry(network = false, httpStatus = null, own = false, errorCount = 4))
        assertFalse(PatientLoading.mayRetry(network = true, httpStatus = 401, own = false, errorCount = 1))
        assertTrue(PatientLoading.mayRetry(network = true, httpStatus = 503, own = false, errorCount = 1))
        assertFalse(PatientLoading.mayRetry(network = false, httpStatus = null, own = true, errorCount = 1))
    }
}
