package strawberrytag.android.playback

import android.content.ComponentName
import android.content.Context
import android.net.Uri
import android.os.Bundle
import androidx.media3.common.MediaItem
import androidx.media3.common.MediaMetadata
import androidx.media3.common.Player
import androidx.media3.session.MediaController
import androidx.media3.session.SessionToken
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.guava.await
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import strawberrytag.android.data.Song
import strawberrytag.android.radio.RadioStation
import strawberrytag.android.resume.AppResume
import strawberrytag.android.resume.AppWorks
import strawberrytag.android.resume.ItemFiles
import strawberrytag.android.resume.ResumeTracker
import strawberrytag.android.resume.toWorkInput
import strawberrytag.android.server.ServerAccess
import java.util.UUID

data class QueueEntry(val index: Int, val mediaId: String, val title: String, val artist: String, val uri: Uri?)

data class PlayerState(
    val connected: Boolean = false,
    val current: QueueEntry? = null,
    val album: String = "",
    val artworkData: ByteArray? = null,
    val isPlaying: Boolean = false,
    val isBuffering: Boolean = false,
    val positionMs: Long = 0,
    val durationMs: Long = 0,
    val shuffle: Boolean = false,
    val repeatMode: Int = Player.REPEAT_MODE_OFF,
    val queue: List<QueueEntry> = emptyList(),
    val currentIndex: Int = -1,
    val speed: Float = 1f,
    /** Läuft ein Sender: ohne Länge, Springen und Tempo. */
    val radio: RadioStation? = null,
) {
    val hasMedia: Boolean get() = current != null
    val progress: Float get() = if (durationMs > 0) (positionMs.toFloat() / durationMs).coerceIn(0f, 1f) else 0f
}

/** Aus der Warteschlange entfernte Einträge mit ihren Stellen, für „Rückgängig“. */
class RemovedEntries(val items: List<Pair<Int, MediaItem>>)

/** Verbindung der Oberfläche zum [PlaybackService] über einen MediaController. */
class PlayerConnection(private val context: Context, private val scope: CoroutineScope) {
    private val _state = MutableStateFlow(PlayerState())
    val state: StateFlow<PlayerState> = _state.asStateFlow()

    private var controller: MediaController? = null
    private var ticker: Job? = null
    private var connectJob: Job? = null

    /** „Öffnen mit“ vor dem Ende des Verbindens, wird gleich danach gespielt. */
    private var pendingUri: Uri? = null
    private var pendingSearch: Pair<String, Bundle?>? = null

    private val listener = object : Player.Listener {
        override fun onEvents(player: Player, events: Player.Events) = publish()
    }

    fun connect() {
        // Beim Drehen kurz nach dem Start läuft das Verbinden noch.
        if (controller != null || connectJob?.isActive == true) return
        connectJob = scope.launch {
            val token = SessionToken(context, ComponentName(context, PlaybackService::class.java))
            val c = MediaController.Builder(context, token).buildAsync().await()
            controller = c
            c.addListener(listener)
            publish()
            pendingUri?.let(::playUri)
            pendingSearch?.let { (query, extras) -> playFromSearch(query, extras) }
            ticker = scope.launch {
                while (isActive) {
                    controller?.let { p -> if (p.isPlaying) _state.update { it.copy(positionMs = p.currentPosition) } }
                    delay(200)
                }
            }
        }
    }

    fun release() {
        ticker?.cancel()
        controller?.removeListener(listener)
        controller?.release()
        controller = null
    }

    private fun publish() {
        val p = controller ?: return
        val queue = (0 until p.mediaItemCount).map { i -> p.getMediaItemAt(i).toEntry(i) }
        val index = p.currentMediaItemIndex
        val meta = p.mediaMetadata
        _state.value = PlayerState(
            connected = true,
            current = p.currentMediaItem?.toEntry(index)?.let {
                // Die vom Player gelesenen Tags haben Vorrang (z. B. nach dem Bearbeiten).
                it.copy(
                    title = meta.title?.toString()?.takeIf { t -> t.isNotBlank() } ?: it.title,
                    artist = meta.artist?.toString()?.takeIf { a -> a.isNotBlank() } ?: it.artist,
                )
            },
            album = meta.albumTitle?.toString().orEmpty(),
            artworkData = meta.artworkData,
            // Beim Rücksprung einer A-B-Schleife soll der Knopf nicht bei jeder Runde kurz auf „Abspielen“ wechseln.
            isPlaying = p.isPlaying ||
                (p.playWhenReady && p.playbackState == Player.STATE_BUFFERING && PlaybackService.abLoopRange.value.endMs != null),
            isBuffering = p.playbackState == Player.STATE_BUFFERING,
            positionMs = p.currentPosition,
            durationMs = if (p.currentMediaItem?.isRadio == true) 0 else p.duration.coerceAtLeast(0),
            shuffle = p.shuffleModeEnabled,
            repeatMode = p.repeatMode,
            queue = queue,
            currentIndex = index,
            speed = p.playbackParameters.speed,
            radio = RadioItems.of(p.currentMediaItem?.mediaId),
        )
    }

    fun play(songs: List<Song>, startIndex: Int = 0, shuffle: Boolean = false) {
        val p = controller ?: return
        if (shuffle && AppResume.enabled(context)) {
            // Gemischt wird nur Musik; ein Hörwerk allein läuft in seiner Reihenfolge.
            val resolver = AppWorks.resolver.value
            val music = songs.filter { resolver.resolve(it.toWorkInput(it.isPodcast, it.isAudiobook)) { emptyList() } == null }
            if (music.isEmpty()) return play(songs)
            if (music.size < songs.size) return start(p, music, 0, 0, shuffle = true)
        }
        start(p, songs, startIndex, 0, shuffle)
    }

    /** Ein Sender ersetzt die Warteschlange. */
    fun playStation(station: RadioStation) {
        val p = controller ?: return
        p.shuffleModeEnabled = false
        p.setMediaItem(station.toMediaItem())
        p.prepare()
        p.play()
    }

    /** Spielt ein Hörwerk ab der gewählten Stelle, ohne Rückfrage. */
    fun playWork(songs: List<Song>, index: Int, positionMs: Long) {
        val p = controller ?: return
        AppResume.choosePosition()
        start(p, songs, index, positionMs, shuffle = false)
    }

    private fun start(p: Player, songs: List<Song>, startIndex: Int, positionMs: Long, shuffle: Boolean) {
        p.shuffleModeEnabled = shuffle
        p.setMediaItems(songs.map { it.toMediaItem() }, startIndex.coerceIn(0, (songs.size - 1).coerceAtLeast(0)), positionMs)
        p.prepare()
        p.play()
    }

    fun playNext(songs: List<Song>): Enqueued? = add(songs, next = true)

    fun enqueue(songs: List<Song>): Enqueued? = add(songs, next = false)

    /** Reiht die Titel ein; null, wenn nichts eingereiht wurde. Ist die Warteschlange leer, startet stattdessen die Wiedergabe. */
    private fun add(songs: List<Song>, next: Boolean): Enqueued? {
        val p = controller ?: return null
        if (songs.isEmpty()) return null
        if (p.mediaItemCount == 0) {
            play(songs)
            return null
        }
        val enqueued = Enqueued(UUID.randomUUID().toString(), songs.size, next)
        p.addMediaItems(if (next) p.currentMediaItemIndex + 1 else p.mediaItemCount, songs.map { it.toMediaItem(enqueued.id, next) })
        return enqueued
    }

    /** Entfernt genau die Einträge, die mit [enqueued] dazugekommen und noch da sind, nie den laufenden Titel. */
    fun undo(enqueued: Enqueued) {
        val p = controller ?: return
        val ids = (0 until p.mediaItemCount).map { p.getMediaItemAt(it).enqueuedId }
        enqueued.rangesToRemove(ids, p.currentMediaItemIndex).forEach { p.removeMediaItems(it.first, it.last + 1) }
    }

    fun playUri(uri: Uri) {
        val p = controller
        pendingUri = if (p == null) uri else null
        if (p == null) return
        p.setMediaItem(MediaItem.Builder().setUri(uri).setMediaId(openedId()).build())
        p.prepare()
        p.play()
    }

    /** „Spiele … mit Quavel“; ohne Text geht es mit der Warteschlange weiter. Was gespielt wird, sucht der Dienst. */
    fun playFromSearch(query: String, extras: Bundle?) {
        val p = controller
        pendingSearch = if (p == null) query to extras else null
        if (p == null) return
        p.setMediaItem(MediaItem.Builder().setRequestMetadata(MediaItem.RequestMetadata.Builder().setSearchQuery(query).setExtras(extras).build()).build(), false)
        p.prepare()
        p.play()
    }

    fun togglePlay() = controller?.run { if (isPlaying || state.value.isPlaying) pause() else { if (playbackState == Player.STATE_ENDED) seekTo(0); play() } }
    fun next() = controller?.seekToNext()
    fun previous() = controller?.seekToPrevious()
    fun seekTo(ms: Long) { if (state.value.radio != null) return; controller?.seekTo(ms); _state.update { it.copy(positionMs = ms) } }
    fun skipTo(index: Int) = controller?.run { seekToDefaultPosition(index); play() }
    fun toggleShuffle() = controller?.run { shuffleModeEnabled = !shuffleModeEnabled }

    /** Schaltet weiter und gibt den neuen Modus zurück; null ohne Verbindung. */
    fun cycleRepeat(): Int? = controller?.run {
        val next = nextRepeatMode(repeatMode)
        repeatMode = next
        next
    }

    /** A-B-Schleife an der aktuellen Stelle setzen; false, wenn das hier nicht geht. */
    fun setLoopStart(): Boolean = PlaybackService.abLoopPlayer?.setStart() == true
    fun setLoopEnd(): Boolean = PlaybackService.abLoopPlayer?.setEnd() == true
    fun clearLoop() = PlaybackService.abLoopPlayer?.clear()

    fun setSpeed(speed: Float) = controller?.setPlaybackSpeed(speed)

    /** Entfernt den Eintrag; null, wenn es ihn nicht gibt oder er gerade läuft. */
    fun removeAt(index: Int): RemovedEntries? {
        val p = controller ?: return null
        if (index !in 0 until p.mediaItemCount || index == p.currentMediaItemIndex) return null
        val removed = RemovedEntries(listOf(index to p.getMediaItemAt(index)))
        p.removeMediaItem(index)
        return removed
    }

    /** Leert die Warteschlange bis auf den laufenden Titel, der ohne Unterbrechung weiterspielt; null, wenn es nichts zu entfernen gibt. */
    fun clearOthers(): RemovedEntries? {
        val p = controller ?: return null
        val current = p.currentMediaItemIndex
        val items = (0 until p.mediaItemCount).filter { it != current }.map { it to p.getMediaItemAt(it) }
        if (items.isEmpty()) return null
        if (current + 1 < p.mediaItemCount) p.removeMediaItems(current + 1, p.mediaItemCount)
        if (current > 0) p.removeMediaItems(0, current)
        return RemovedEntries(items)
    }

    /** Setzt entfernte Einträge wieder an ihre Stelle. */
    fun restore(removed: RemovedEntries) {
        val p = controller ?: return
        removed.items.runs().forEach { (index, items) -> p.addMediaItems(index.coerceAtMost(p.mediaItemCount), items.map { it.withoutPlayNext() }) }
    }

    /** Beendet die Wiedergabe und leert die Warteschlange ganz. */
    fun clear() = controller?.clearMediaItems()

    fun move(from: Int, to: Int) = controller?.moveMediaItem(from, to)

    /** Nach dem Speichern von Tags: betroffene Einträge mit neuen Angaben ersetzen, ohne die Wiedergabe zu unterbrechen. */
    fun refresh(songs: List<Song>) {
        val p = controller ?: return
        val byId = songs.associateBy { it.id.toString() }
        for (i in 0 until p.mediaItemCount) {
            val item = p.getMediaItemAt(i)
            val song = byId[item.mediaId] ?: continue
            p.replaceMediaItem(i, song.toMediaItem(item.enqueuedId))
        }
    }

    /** Sleep-Timer: Pause nach der Zeit, null schaltet ihn aus. */
    fun sleepIn(minutes: Int?) = PlaybackService.sleepIn(minutes)

    /** Sleep-Timer: Pause am Ende des laufenden Titels. */
    fun sleepAtEnd() = PlaybackService.sleepAtEnd(true)
}

/** Aus → Warteschlange → Titel → aus. */
internal fun nextRepeatMode(mode: Int): Int = when (mode) {
    Player.REPEAT_MODE_OFF -> Player.REPEAT_MODE_ALL
    Player.REPEAT_MODE_ALL -> Player.REPEAT_MODE_ONE
    else -> Player.REPEAT_MODE_OFF
}

internal const val EXTRA_SONG_ID = "song_id"

private const val OPENED = "opened:"

/** Medien-ID für „Öffnen mit“. Nicht die Adresse: Die ID sehen auch andere Apps, die sich mit der Medien-Sitzung verbinden. */
internal fun openedId() = OPENED + UUID.randomUUID()

/** Ob der Titel mit [openedId] über „Öffnen mit“ kam. */
internal fun isOpenedId(mediaId: String) = mediaId.startsWith(OPENED)

/** Kennung aus [Enqueued.id], nur für „Rückgängig“; wird nicht mit der Warteschlange gespeichert. */
internal const val EXTRA_ENQUEUED_ID = "enqueued_id"

/** Kennzeichnet „Als Nächstes“ für [PlayNextPlayer]; wird nicht gespeichert. */
internal const val EXTRA_PLAY_NEXT = "play_next"

internal val MediaItem.playNext: Boolean get() = mediaMetadata.extras?.getBoolean(EXTRA_PLAY_NEXT) == true

/** Beim Zurücksetzen zählt die alte Stelle, nicht mehr „Als Nächstes“. */
private fun MediaItem.withoutPlayNext(): MediaItem {
    if (!playNext) return this
    val extras = Bundle(mediaMetadata.extras).apply { remove(EXTRA_PLAY_NEXT) }
    return buildUpon().setMediaMetadata(mediaMetadata.buildUpon().setExtras(extras).build()).build()
}

private val MediaItem.enqueuedId: String? get() = mediaMetadata.extras?.getString(EXTRA_ENQUEUED_ID)

fun Song.toMediaItem(enqueuedId: String? = null, playNext: Boolean = false): MediaItem = MediaItem.Builder()
    // Dateiname und Ordner nicht in die Extras, siehe ItemFiles.
    .setMediaId(id.toString().also { ItemFiles.remember(it, displayName, relativePath) })
    .setUri(uri)
    .setMediaMetadata(
        MediaMetadata.Builder()
            .setTitle(title)
            .setArtist(artist)
            .setAlbumTitle(album)
            .setAlbumArtist(albumArtist)
            .setGenre(genre)
            .setTrackNumber(track)
            .setDiscNumber(disc.takeIf { it > 0 })
            .setReleaseYear(year.takeIf { it > 0 })
            .setIsPlayable(true)
            .setIsBrowsable(false)
            // Cover vom eigenen Server: eine Adresse ohne Zugangsdaten, die der Dienst selbst auflöst.
            .setArtworkUri(ServerAccess.coverId(uri)?.let(ServerAccess::coverUri))
            .setExtras(
                Bundle().apply {
                    putLong(EXTRA_SONG_ID, id)
                    if (enqueuedId != null) putString(EXTRA_ENQUEUED_ID, enqueuedId)
                    if (playNext) putBoolean(EXTRA_PLAY_NEXT, true)
                    // Für die Hörpositionen: Erkennung (MediaStore) und Titel-Schlüssel (mit Länge).
                    putLong(ResumeTracker.EXTRA_DURATION_MS, durationMs)
                    putBoolean(ResumeTracker.EXTRA_IS_PODCAST, isPodcast)
                    putBoolean(ResumeTracker.EXTRA_IS_AUDIOBOOK, isAudiobook)
                },
            )
            .build(),
    )
    .build()

private fun MediaItem.toEntry(index: Int) = QueueEntry(
    index = index,
    mediaId = mediaId,
    title = mediaMetadata.title?.toString().orEmpty().ifBlank { if (isRadio) "" else localConfiguration?.uri?.lastPathSegment.orEmpty() },
    artist = mediaMetadata.artist?.toString().orEmpty(),
    // Beim Sender nur das Bild: Seine Adresse braucht die Oberfläche nicht.
    uri = if (isRadio) mediaMetadata.artworkUri else localConfiguration?.uri,
)
