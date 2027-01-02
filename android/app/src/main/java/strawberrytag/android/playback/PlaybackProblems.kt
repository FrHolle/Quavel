package strawberrytag.android.playback

import androidx.annotation.OptIn
import androidx.media3.common.C
import androidx.media3.common.PlaybackException
import androidx.media3.common.Player
import androidx.media3.common.util.UnstableApi
import androidx.media3.datasource.HttpDataSource
import androidx.media3.exoplayer.upstream.DefaultLoadErrorHandlingPolicy
import androidx.media3.exoplayer.upstream.LoadErrorHandlingPolicy
import kotlinx.coroutines.flow.MutableStateFlow
import strawberrytag.android.HasUiText
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.server.ServerAccess

/** Was nach einem Fehler geschieht. */
internal enum class ProblemKind {
    /** Der Titel selbst ist defekt oder fehlt: weiter mit dem nächsten. */
    Track,

    /** Keine Verbindung zum Server: an der Stelle anhalten, der nächste Titel hätte dasselbe Problem. */
    Network,

    /** Der Server lehnt ab, etwa wegen der Anmeldung. */
    Server,

    /** Tonausgabe oder etwas Unerwartetes. */
    Other,
}

/** Ordnet einen Fehler des Players ein; [httpStatus] ist die Antwort des Servers, falls es eine gab. */
internal fun problemKind(errorCode: Int, httpStatus: Int?, fromServer: Boolean): ProblemKind = when (errorCode) {
    PlaybackException.ERROR_CODE_IO_NETWORK_CONNECTION_FAILED, PlaybackException.ERROR_CODE_IO_NETWORK_CONNECTION_TIMEOUT -> ProblemKind.Network
    PlaybackException.ERROR_CODE_IO_BAD_HTTP_STATUS -> if (httpStatus == 404 || httpStatus == 410) ProblemKind.Track else ProblemKind.Server
    PlaybackException.ERROR_CODE_IO_UNSPECIFIED -> if (fromServer) ProblemKind.Network else ProblemKind.Track
    PlaybackException.ERROR_CODE_DECODING_RESOURCES_RECLAIMED -> ProblemKind.Other
    // 2xxx Lesen, 3xxx Dateiformat, 4xxx Dekodieren
    in 2000..4999 -> ProblemKind.Track
    else -> ProblemKind.Other
}

internal fun Throwable.causes(): Sequence<Throwable> = generateSequence(this) { it.cause }.take(10)

/**
 * Meldet Fehler der Wiedergabe und macht wenn möglich mit dem nächsten Titel weiter.
 * Nach [MAX_IN_A_ROW] Titeln hintereinander ist Schluss, sonst liefe eine Liste ohne lesbare Dateien im Kreis.
 */
@OptIn(UnstableApi::class)
class PlaybackProblems(
    private val player: Player,
    private val message: MutableStateFlow<UiText?>,
    /** Ob der laufende Sender schon Ton geliefert hat. */
    private val radioPlayed: () -> Boolean = { false },
) : Player.Listener {
    private var inARow = 0

    override fun onIsPlayingChanged(isPlaying: Boolean) {
        if (isPlaying) inARow = 0
    }

    override fun onPlayerError(error: PlaybackException) {
        // Nur vorbereitet, etwa die Warteschlange vom letzten Mal: Beim Abspielen wird es noch einmal versucht.
        if (!player.playWhenReady) return
        val item = player.currentMediaItem ?: return
        val own = error.causes().firstNotNullOfOrNull { (it as? HasUiText)?.text }
        val status = error.causes().filterIsInstance<HttpDataSource.InvalidResponseCodeException>().firstOrNull()?.responseCode
        if (item.isRadio) {
            // Darum kümmert sich RadioPlayback.
            if (error.errorCode == PlaybackException.ERROR_CODE_BEHIND_LIVE_WINDOW) return
            val upgraded = RadioItems.of(item.mediaId)?.upgraded == true
            // Nie zum nächsten Eintrag springen: Wer einen Sender gewählt hat, soll erfahren, warum er nicht läuft.
            return stop(UiText.Res(radioProblem(error.errorCode, status, error.causes().toList(), upgraded, radioPlayed()).text))
        }
        val kind = if (own != null) ProblemKind.Server else problemKind(error.errorCode, status, ServerAccess.isServerUri(item.localConfiguration?.uri))
        when (kind) {
            ProblemKind.Track -> skip(item.mediaMetadata.title?.toString().orEmpty())
            ProblemKind.Network -> stop(UiText.Res(R.string.problem_network))
            ProblemKind.Server -> stop(own ?: UiText.Res(R.string.problem_server))
            ProblemKind.Other -> stop(UiText.Res(R.string.problem_other))
        }
    }

    private fun skip(title: String) {
        inARow++
        // Kurz halten, die Meldung zeigt nur zwei Zeilen.
        val name = if (title.isBlank()) UiText.Res(R.string.unknown_song) else UiText.Raw(if (title.length > MAX_TITLE) title.take(MAX_TITLE).trimEnd() + "…" else title)
        val next = player.nextMediaItemIndex
        when {
            inARow >= MAX_IN_A_ROW -> stop(UiText.Res(R.string.problem_several))
            next == C.INDEX_UNSET || next == player.currentMediaItemIndex -> stop(UiText.Res(R.string.problem_track, name))
            else -> {
                message.value = UiText.Res(R.string.problem_track_skipped, name)
                player.seekToNextMediaItem()
                player.prepare()
            }
        }
    }

    /** Anhalten statt nur stehen bleiben, damit Widget und Benachrichtigung „Abspielen“ anbieten; das versucht es an derselben Stelle neu. */
    private fun stop(text: UiText) {
        inARow = 0
        message.value = text
        player.pause()
    }

    private companion object {
        const val MAX_IN_A_ROW = 3
        const val MAX_TITLE = 40
    }
}

/**
 * Ist das Netz weg, versucht es der Player länger als üblich, bevor er aufgibt; solange steht er auf „lädt“.
 * Lehnt der Server ab, hilft Wiederholen nicht. Für Dateien auf dem Gerät bleibt es bei wenigen Versuchen.
 */
@OptIn(UnstableApi::class)
class PatientLoading : DefaultLoadErrorHandlingPolicy(NETWORK_TRIES) {
    override fun getRetryDelayMsFor(loadErrorInfo: LoadErrorHandlingPolicy.LoadErrorInfo): Long {
        val causes = loadErrorInfo.exception.causes().toList()
        val status = causes.filterIsInstance<HttpDataSource.InvalidResponseCodeException>().firstOrNull()?.responseCode
        val network = causes.any { it is HttpDataSource.HttpDataSourceException }
        if (!mayRetry(network, status, causes.any { it is HasUiText }, loadErrorInfo.errorCount)) return C.TIME_UNSET
        return super.getRetryDelayMsFor(loadErrorInfo)
    }

    internal companion object {
        const val NETWORK_TRIES = 15
        const val FILE_TRIES = 3

        fun mayRetry(network: Boolean, httpStatus: Int?, own: Boolean, errorCount: Int): Boolean = when {
            own -> false
            httpStatus != null -> (httpStatus >= 500 || httpStatus == 408 || httpStatus == 429) && errorCount <= FILE_TRIES
            else -> errorCount <= if (network) NETWORK_TRIES else FILE_TRIES
        }
    }
}
