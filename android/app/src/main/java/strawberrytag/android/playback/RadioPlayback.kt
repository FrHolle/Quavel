package strawberrytag.android.playback

import android.net.Uri
import androidx.annotation.OptIn
import androidx.media3.common.C
import androidx.media3.common.MediaItem
import androidx.media3.common.MediaMetadata
import androidx.media3.common.Metadata
import androidx.media3.common.MimeTypes
import androidx.media3.common.PlaybackException
import androidx.media3.common.Player
import androidx.media3.common.util.UnstableApi
import androidx.media3.datasource.DataSource
import androidx.media3.datasource.DataSpec
import androidx.media3.datasource.DefaultHttpDataSource
import androidx.media3.datasource.HttpDataSource
import androidx.media3.datasource.TransferListener
import androidx.media3.exoplayer.drm.DrmSessionManagerProvider
import androidx.media3.exoplayer.hls.HlsMediaSource
import androidx.media3.exoplayer.source.MediaSource
import androidx.media3.exoplayer.source.ProgressiveMediaSource
import androidx.media3.exoplayer.upstream.DefaultLoadErrorHandlingPolicy
import androidx.media3.exoplayer.upstream.LoadErrorHandlingPolicy
import androidx.media3.extractor.metadata.icy.IcyInfo
import androidx.media3.extractor.metadata.id3.TextInformationFrame
import java.io.IOException
import java.net.UnknownHostException
import java.util.concurrent.ConcurrentHashMap
import javax.net.ssl.SSLException
import strawberrytag.android.R
import strawberrytag.android.radio.RadioHttp
import strawberrytag.android.radio.RadioStation
import strawberrytag.android.radio.StreamTitle

/**
 * Die Sender in der Warteschlange, nach Medien-ID. Sie bleiben im Prozess der App: Was an einem `MediaItem` steht, sehen auch
 * andere Apps, und eigene Adressen können Zugangsschlüssel enthalten.
 */
object RadioItems {
    private const val SCHEME = "quavel-radio"
    private val stations = ConcurrentHashMap<String, RadioStation>()

    fun remember(station: RadioStation) {
        stations[station.mediaId] = station
    }

    fun of(mediaId: String?): RadioStation? = mediaId?.let(stations::get)

    /** Steht für das Senderbild, ohne seine Adresse zu nennen. */
    fun imageUri(station: RadioStation): Uri = Uri.Builder().scheme(SCHEME).authority("image").appendPath(station.id).build()

    /** Kennung des Senders zu [imageUri], sonst null. */
    fun imageId(uri: Uri?): String? = uri?.takeIf { it.scheme == SCHEME }?.lastPathSegment
}

internal val MediaItem.isRadio: Boolean get() = RadioStation.isRadio(mediaId)

/** Merkt sich den Sender und liefert seinen Eintrag. Bis der Sender einen Titel schickt, steht dort sein Name. */
fun RadioStation.toMediaItem(): MediaItem {
    RadioItems.remember(this)
    return MediaItem.Builder()
        .setMediaId(mediaId)
        .setUri(url)
        .setMimeType(if (hls) MimeTypes.APPLICATION_M3U8 else null)
        .setMediaMetadata(
            MediaMetadata.Builder().setTitle(name).setStation(name).setMediaType(MediaMetadata.MEDIA_TYPE_RADIO_STATION)
                .setArtworkUri(if (image.isEmpty()) null else RadioItems.imageUri(this))
                .setIsPlayable(true).setIsBrowsable(false).build(),
        )
        .build()
}

/** Titel und Interpret für die Anzeige. Nennt der Sender keinen Interpreten, steht dort der Sender, damit er überall zu sehen ist. */
internal fun radioDisplay(station: String, title: StreamTitle?): Pair<String, String?> =
    if (title == null) station to null else title.title to title.artist.ifEmpty { station }

/** Bei Sendern gibt es nichts zu springen und kein Tempo; der nächste Eintrag bleibt erreichbar, wenn es einen gibt. */
@OptIn(UnstableApi::class)
internal fun radioCommands(commands: Player.Commands, hasPrevious: Boolean, hasNext: Boolean): Player.Commands {
    val builder = commands.buildUpon().removeAll(
        Player.COMMAND_SEEK_IN_CURRENT_MEDIA_ITEM, Player.COMMAND_SEEK_BACK, Player.COMMAND_SEEK_FORWARD, Player.COMMAND_SET_SPEED_AND_PITCH,
    )
    if (!hasPrevious) builder.removeAll(Player.COMMAND_SEEK_TO_PREVIOUS, Player.COMMAND_SEEK_TO_PREVIOUS_MEDIA_ITEM)
    if (!hasNext) builder.removeAll(Player.COMMAND_SEEK_TO_NEXT, Player.COMMAND_SEEK_TO_NEXT_MEDIA_ITEM)
    return builder.build()
}

/**
 * Live-Verhalten: Titel vom Sender anzeigen und nach einer Pause neu verbinden, damit der aktuelle Stand läuft statt des alten
 * Puffers. Neu verbunden nach einem Abriss wird in [RadioSources].
 */
@OptIn(UnstableApi::class)
class RadioPlayback(
    private val player: Player,
    /** Einmal je Start, sobald Ton kommt. */
    private val onStarted: (RadioStation) -> Unit = {},
) : Player.Listener {
    private var mediaId: String? = null
    private var paused = false

    /** Ob der laufende Sender schon Ton geliefert hat; gelesen auch beim Laden. */
    @Volatile var played = false
        private set

    fun attach() = player.addListener(this)

    private fun current(): MediaItem? = player.currentMediaItem?.takeIf { it.isRadio }

    override fun onMediaItemTransition(mediaItem: MediaItem?, reason: Int) {
        // Ein neuer Titel desselben Senders ist kein neuer Start.
        if (mediaItem?.mediaId == mediaId && reason == Player.MEDIA_ITEM_TRANSITION_REASON_PLAYLIST_CHANGED && player.isPlaying) return
        mediaId = mediaItem?.mediaId
        played = false
        paused = false
    }

    override fun onIsPlayingChanged(isPlaying: Boolean) {
        if (!isPlaying || played) return
        val item = current() ?: return
        played = true
        RadioItems.of(item.mediaId)?.let(onStarted)
    }

    override fun onPlayWhenReadyChanged(playWhenReady: Boolean, reason: Int) {
        if (current() == null) return
        if (!playWhenReady) {
            paused = player.playbackState != Player.STATE_IDLE
            return
        }
        val reconnect = paused
        paused = false
        if (reconnect) player.stop() else if (player.playbackState != Player.STATE_IDLE) return
        player.seekToDefaultPosition()
        player.prepare()
    }

    override fun onPlayerError(error: PlaybackException) {
        // HLS: So lange unterbrochen, dass der Sender die Stelle nicht mehr anbietet.
        if (error.errorCode != PlaybackException.ERROR_CODE_BEHIND_LIVE_WINDOW || current() == null || !player.playWhenReady) return
        player.seekToDefaultPosition()
        player.prepare()
    }

    override fun onMetadata(metadata: Metadata) {
        val item = current() ?: return
        val entries = (0 until metadata.length()).map(metadata::get)
        val icy = entries.filterIsInstance<IcyInfo>().firstOrNull()
        val frames = entries.filterIsInstance<TextInformationFrame>().associate { it.id to it.values.firstOrNull() }
        val title = when {
            icy != null -> StreamTitle.parse(icy.title)
            // HLS schickt die Titel als ID3.
            frames["TIT2"] != null -> StreamTitle.parse(listOfNotNull(frames["TPE1"]?.takeIf { it.isNotBlank() }, frames["TIT2"]).joinToString(" - "))
            else -> return
        }
        val (shown, artist) = radioDisplay(item.mediaMetadata.station?.toString().orEmpty(), title)
        val old = item.mediaMetadata
        if (old.title?.toString() == shown && old.artist?.toString() == artist) return
        player.replaceMediaItem(
            player.currentMediaItemIndex,
            item.buildUpon().setMediaMetadata(old.buildUpon().setTitle(shown).setArtist(artist).build()).build(),
        )
    }
}

/** Was bei einem Sender schiefging; die Adresse steht nie dabei. */
internal enum class RadioProblem(val text: Int) {
    NoHttps(R.string.radio_error_no_https), NotFound(R.string.radio_error_not_found), Refused(R.string.radio_error_refused),
    Format(R.string.radio_error_format), Unreachable(R.string.radio_error_unreachable),
}

internal fun radioProblem(errorCode: Int, httpStatus: Int?, causes: List<Throwable>, upgraded: Boolean, played: Boolean): RadioProblem = when {
    errorCode == PlaybackException.ERROR_CODE_IO_CLEARTEXT_NOT_PERMITTED -> RadioProblem.NoHttps
    // Weiterleitungen innerhalb von https folgt Android selbst, hier kommt nur der Wechsel zu http an.
    httpStatus in 300..399 -> RadioProblem.NoHttps
    httpStatus == 404 || httpStatus == 410 -> RadioProblem.NotFound
    httpStatus != null -> RadioProblem.Refused
    errorCode in 3000..4999 -> RadioProblem.Format
    played || causes.any { it is UnknownHostException } -> RadioProblem.Unreachable
    upgraded || causes.any { it is SSLException } -> RadioProblem.NoHttps
    else -> RadioProblem.Unreachable
}

/** Lief der Sender schon, lange neu versuchen; beim ersten Verbinden soll die Meldung bald kommen. */
internal fun mayRetryRadio(played: Boolean, httpStatus: Int?, secureFailed: Boolean, errorCount: Int): Boolean = when {
    httpStatus != null && httpStatus < 500 && httpStatus != 408 && httpStatus != 429 -> false
    !played && secureFailed -> false
    else -> errorCount <= if (played) PatientLoading.NETWORK_TRIES else FIRST_TRIES
}

private const val FIRST_TRIES = 2

/** Quellen für Sender, alles andere geht an [other]. Sender bekommen nie Zugangsdaten und laufen nur über https. */
@OptIn(UnstableApi::class)
class RadioSources(private val other: MediaSource.Factory, private val played: () -> Boolean) : MediaSource.Factory {
    private val http = DefaultHttpDataSource.Factory()
        .setUserAgent(RadioHttp.USER_AGENT)
        .setAllowCrossProtocolRedirects(false)
        .setConnectTimeoutMs(10_000)
        .setReadTimeoutMs(15_000)
    private val loading = object : DefaultLoadErrorHandlingPolicy(PatientLoading.NETWORK_TRIES) {
        override fun getRetryDelayMsFor(loadErrorInfo: LoadErrorHandlingPolicy.LoadErrorInfo): Long {
            val causes = loadErrorInfo.exception.causes().toList()
            val status = causes.filterIsInstance<HttpDataSource.InvalidResponseCodeException>().firstOrNull()?.responseCode
            val secureFailed = causes.any { it is SSLException || it is HttpDataSource.CleartextNotPermittedException }
            if (!mayRetryRadio(played(), status, secureFailed, loadErrorInfo.errorCount)) return C.TIME_UNSET
            return super.getRetryDelayMsFor(loadErrorInfo)
        }
    }
    private val live = ProgressiveMediaSource.Factory({ EndlessSource(http.createDataSource()) }).setLoadErrorHandlingPolicy(loading)
    private val hls = HlsMediaSource.Factory(http).setLoadErrorHandlingPolicy(loading)

    override fun createMediaSource(mediaItem: MediaItem): MediaSource = when {
        !mediaItem.isRadio -> other.createMediaSource(mediaItem)
        mediaItem.localConfiguration?.mimeType == MimeTypes.APPLICATION_M3U8 -> hls.createMediaSource(mediaItem)
        else -> live.createMediaSource(mediaItem)
    }

    override fun getSupportedTypes(): IntArray = other.supportedTypes

    override fun setDrmSessionManagerProvider(provider: DrmSessionManagerProvider): MediaSource.Factory = apply { other.setDrmSessionManagerProvider(provider) }

    override fun setLoadErrorHandlingPolicy(policy: LoadErrorHandlingPolicy): MediaSource.Factory = apply { other.setLoadErrorHandlingPolicy(policy) }
}

/** Ein Sender hat kein Ende: Hört der Datenstrom auf, ist das ein Abriss. Der Player verbindet dann neu, statt weiterzugehen. */
@OptIn(UnstableApi::class)
internal class EndlessSource(private val source: DataSource) : DataSource {
    override fun read(buffer: ByteArray, offset: Int, length: Int): Int {
        val n = source.read(buffer, offset, length)
        if (n == C.RESULT_END_OF_INPUT) throw IOException("end of stream")
        return n
    }

    override fun open(dataSpec: DataSpec): Long = source.open(dataSpec)
    override fun addTransferListener(listener: TransferListener) = source.addTransferListener(listener)
    override fun getUri(): Uri? = source.uri
    override fun getResponseHeaders(): Map<String, List<String>> = source.responseHeaders
    override fun close() = source.close()
}
