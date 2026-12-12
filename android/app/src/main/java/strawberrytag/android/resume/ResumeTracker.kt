package strawberrytag.android.resume

import androidx.media3.common.MediaItem
import androidx.media3.common.Player
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch

/**
 * Merkt sich die Stelle jedes Hörwerks, damit Musik zwischendurch sie nicht wegnimmt.
 * Gegenstück zu `src/resume/resumemanager.cpp`; Regeln aus `releases/KONZEPT-hoerpositionen.md`, Abschnitt 6.
 *
 * Einbau im `PlaybackService` (nach dem Bauen des Players):
 * ```
 * resumeTracker = ResumeTracker(player, AppResume.store(this), scope).also { it.attach() }
 * ```
 * und in `onDestroy()`: `resumeTracker?.detach()`.
 */
class ResumeTracker(
    private val player: Player,
    private val store: ResumeStore,
    private val scope: CoroutineScope,
    private val inputOf: (MediaItem) -> WorkInput? = ::defaultInput,
    private val genres: () -> List<String> = { WorkKey.DEFAULT_GENRES },
    private val now: () -> Long = { System.currentTimeMillis() },
) : Player.Listener {

    private data class Current(
        val work: String,
        val kind: String,
        var track: String,
        var index: Int,
        var posMs: Long = 0,
        var durMs: Long = 0,
        var listenedMs: Long = 0,
    )

    private var current: Current? = null
    private var ticker: Job? = null
    private var ticksSinceSave = 0

    fun attach() {
        player.addListener(this)
        player.currentMediaItem?.let { enter(it, player.currentMediaItemIndex, manual = false) }
        if (player.isPlaying) startTicker()
    }

    fun detach() {
        saveCurrent(commit = true)
        store.flush()
        ticker?.cancel()
        player.removeListener(this)
    }

    override fun onMediaItemTransition(mediaItem: MediaItem?, reason: Int) {
        val manual = reason != Player.MEDIA_ITEM_TRANSITION_REASON_AUTO && reason != Player.MEDIA_ITEM_TRANSITION_REASON_REPEAT
        val next = mediaItem?.let(inputOf)
        val nextKind = next?.let { WorkKey.detectKind(it, genres()) }.orEmpty()
        val nextWork = if (nextKind.isEmpty()) "" else WorkKey.forSong(next!!, nextKind)
        val cur = current
        if (cur != null && cur.work != nextWork) leave(nextWork)
        if (mediaItem == null || nextWork.isEmpty()) {
            current = null
            if (cur != null) player.setPlaybackSpeed(1f)
            return
        }
        enter(mediaItem, player.currentMediaItemIndex, manual)
    }

    override fun onIsPlayingChanged(isPlaying: Boolean) {
        if (isPlaying) startTicker()
        else {
            ticker?.cancel()
            // Pause, Anruf, Kopfhörer abgezogen, Ende der Warteschlange.
            if (player.playbackState == Player.STATE_ENDED) leave("") else saveCurrent(commit = true)
        }
    }

    private fun enter(item: MediaItem, index: Int, manual: Boolean) {
        val input = inputOf(item) ?: return
        val kind = WorkKey.detectKind(input, genres())
        if (kind.isEmpty()) return
        val work = WorkKey.forSong(input, kind)
        val track = WorkKey.songKey(input)
        val cur = current
        if (cur != null && cur.work == work) {
            // Nächstes Kapitel desselben Werks.
            cur.track = track
            cur.index = index
            cur.posMs = 0
            cur.durMs = input.durationMs
            if (store.get(work)?.isInProgress == true) saveCurrent(commit = false)
            return
        }
        val c = Current(work, kind, track, index, durMs = input.durationMs)
        current = c
        ticksSinceSave = 0

        val record = store.get(work)
        player.setPlaybackSpeed(safeSpeed(record?.speed))
        if (record == null || record.isExpired(now())) return
        val resumeMs = (record.posMs - ResumeRecord.rewindMs(now() - ResumeRecord.clockMs(record.t))).coerceAtLeast(0)

        if (record.track == track) {
            if (resumeMs < MIN_RESUME_MS || player.currentPosition > MIN_RESUME_MS) return
            c.posMs = resumeMs
            c.listenedMs = MIN_LISTENED_MS
            player.seekTo(resumeMs)
            return
        }
        // Album/Ordner von vorn gestartet → weiter beim gemerkten Kapitel; ein gewähltes Kapitel spielt dieses Kapitel.
        if (!manual || !isFirstIndexOfWork(work, index)) return
        val target = indexOfTrack(work, record.track)
        if (target < 0 || target == index) return
        c.listenedMs = MIN_LISTENED_MS
        player.seekTo(target, resumeMs)
    }

    private fun leave(nextWork: String) {
        val cur = current ?: return
        val nearEnd = cur.durMs > 0 && (cur.durMs - cur.posMs <= NEAR_END_MS || cur.posMs >= NEAR_END_RATIO * cur.durMs)
        if (nearEnd && nextWork != cur.work) {
            val nextIndex = (cur.index + 1 until player.mediaItemCount).firstOrNull { workOf(player.getMediaItemAt(it)) == cur.work }
            val existing = store.get(cur.work)
            if (nextIndex != null) {
                // Kapitel zu Ende, danach kam etwas anderes: beim nächsten Kapitel weitermachen.
                cur.track = player.getMediaItemAt(nextIndex).let(inputOf)?.let(WorkKey::songKey) ?: cur.track
                cur.posMs = 0
                cur.durMs = 0
                saveCurrent(commit = true)
            } else if (existing?.isInProgress == true || cur.listenedMs >= MIN_LISTENED_MS) {
                store.setLocal(
                    (existing ?: ResumeRecord(cur.work, cur.kind, cur.track)).copy(
                        work = cur.work, kind = cur.kind, track = cur.track, posMs = cur.posMs,
                        trackDurMs = cur.durMs, state = ResumeRecord.STATE_FINISHED,
                    ),
                    commit = true,
                )
            }
        } else {
            saveCurrent(commit = true)
        }
        current = null
    }

    private fun saveCurrent(commit: Boolean) {
        val cur = current ?: return
        val existing = store.get(cur.work)
        val hasRecord = existing?.isInProgress == true
        if (!hasRecord && cur.listenedMs < MIN_LISTENED_MS) return
        if (hasRecord && !commit && existing!!.track == cur.track && existing.posMs == cur.posMs) return
        store.setLocal(
            ResumeRecord(
                work = cur.work, kind = cur.kind, track = cur.track, posMs = cur.posMs, trackDurMs = cur.durMs,
                speed = existing?.speed ?: 1.0, pinned = existing?.pinned ?: false,
            ),
            commit,
        )
    }

    private fun startTicker() {
        ticker?.cancel()
        ticker = scope.launch {
            while (isActive) {
                delay(TICK_MS)
                val cur = current ?: continue
                cur.posMs = player.currentPosition.coerceAtLeast(0)
                if (player.duration > 0) cur.durMs = player.duration
                cur.listenedMs += TICK_MS
                if (++ticksSinceSave >= TICKS_PER_SAVE) {
                    ticksSinceSave = 0
                    saveCurrent(commit = false)
                    store.flush()
                }
            }
        }
    }

    private fun workOf(item: MediaItem): String {
        val input = inputOf(item) ?: return ""
        val kind = WorkKey.detectKind(input, genres())
        return if (kind.isEmpty()) "" else WorkKey.forSong(input, kind)
    }

    private fun isFirstIndexOfWork(work: String, index: Int) = (0 until index).none { workOf(player.getMediaItemAt(it)) == work }

    private fun indexOfTrack(work: String, track: String) = (0 until player.mediaItemCount).firstOrNull { i ->
        val item = player.getMediaItemAt(i)
        inputOf(item)?.let(WorkKey::songKey) == track && workOf(item) == work
    } ?: -1

    companion object {
        /** Geschwindigkeit aus Datei oder Sync begrenzen: ExoPlayer lehnt 0, negative Werte und NaN mit einer Ausnahme ab. */
        fun safeSpeed(speed: Double?): Float =
            speed?.takeIf { it.isFinite() }?.coerceIn(0.25, 4.0)?.toFloat() ?: 1f

        const val MIN_LISTENED_MS = 2L * 60 * 1000
        const val MIN_RESUME_MS = 5_000L
        const val NEAR_END_MS = 30_000L
        const val NEAR_END_RATIO = 0.97
        const val TICK_MS = 1_000L
        const val TICKS_PER_SAVE = 15

        /** Extras, die `Song.toMediaItem()` mitgeben sollte, damit `.m4b`, Ordner und MediaStore-Flags erkannt werden. */
        const val EXTRA_DISPLAY_NAME = "display_name"
        const val EXTRA_RELATIVE_PATH = "relative_path"
        const val EXTRA_IS_PODCAST = "is_podcast"
        const val EXTRA_IS_AUDIOBOOK = "is_audiobook"
        const val EXTRA_DURATION_MS = "duration_ms"

        fun defaultInput(item: MediaItem): WorkInput {
            val m = item.mediaMetadata
            val extras = m.extras
            return WorkInput(
                title = m.title?.toString().orEmpty(),
                album = m.albumTitle?.toString().orEmpty(),
                albumArtist = m.albumArtist?.toString().orEmpty(),
                artist = m.artist?.toString().orEmpty(),
                genre = m.genre?.toString().orEmpty(),
                track = m.trackNumber ?: 0,
                disc = m.discNumber ?: 0,
                durationMs = extras?.getLong(EXTRA_DURATION_MS) ?: 0,
                fileName = extras?.getString(EXTRA_DISPLAY_NAME).orEmpty().ifEmpty { item.localConfiguration?.uri?.lastPathSegment.orEmpty() },
                folder = extras?.getString(EXTRA_RELATIVE_PATH).orEmpty().trimEnd('/'),
                isPodcast = extras?.getBoolean(EXTRA_IS_PODCAST) ?: false,
                isAudiobook = extras?.getBoolean(EXTRA_IS_AUDIOBOOK) ?: false,
            )
        }
    }
}
