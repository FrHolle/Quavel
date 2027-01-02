package strawberrytag.android.resume

import androidx.media3.common.MediaItem
import androidx.media3.common.PlaybackParameters
import androidx.media3.common.Player
import kotlin.math.abs
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import strawberrytag.android.radio.RadioStation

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
    /** Ein Sender ist nie ein Hörwerk, auch nicht mit dem Genre „Hörbuch“. */
    private val inputOf: (MediaItem) -> WorkInput? = { if (RadioStation.isRadio(it.mediaId)) null else defaultInput(it) },
    private val resolver: () -> WorkResolver = { WorkResolver() },
    /** Vor dem Fortsetzen fragen; die offene Frage steht in [prompt]. */
    private val ask: () -> Boolean = { false },
    private val prompt: MutableStateFlow<ResumePrompt?> = MutableStateFlow(null),
    private val now: () -> Long = { System.currentTimeMillis() },
    private val enabled: () -> Boolean = { true },
    /** Lieder in einem Hörbuch laufen in normaler Geschwindigkeit. */
    private val musicNormalSpeed: () -> Boolean = { true },
    /** Ob die Stelle dieses Starts schon entschieden ist („Weiterhören“, „Von vorn“), siehe [AppResume.choosePosition]. */
    private val takeChosenPosition: () -> Boolean = { false },
    private val currentWork: MutableStateFlow<WorkInfo?> = MutableStateFlow(null),
    /** Rücksprung einer A-B-Schleife: keine Pause, sonst würde bei jeder Runde gespeichert und abgeglichen. */
    private val loopJumping: () -> Boolean = { false },
) : Player.Listener {

    private data class Current(
        var info: WorkInfo,
        var index: Int,
        var posMs: Long = 0,
        var durMs: Long = 0,
        var listenedMs: Long = 0,
        /** Im laufenden Titel gehört; Durchblättern der Kapitel zählt nicht als Hören. */
        var trackListenedMs: Long = 0,
        /** Ob seit dem Titelstart etwas lief; das Warten an der gemerkten Stelle speichert sie nicht neu. */
        var touched: Boolean = false,
        /** Geschwindigkeit des Werks, auch solange es noch keinen Eintrag hat. */
        var speed: Double = 1.0,
    )

    private var current: Current? = null
    private var ticker: Job? = null
    private var ticksSinceSave = 0
    /** Seit einem Rücksprung läuft noch kein Ton; eine Pause meldet der Player dann nicht mehr als „spielt nicht“. */
    private var bridging = false
    private var promptJob: Job? = null
    private var promptStartedMs = 0L
    /** Frage für einen angehaltenen Titel, gestellt erst beim Abspielen. */
    private var pendingPrompt: (() -> Unit)? = null
    /** „Zufällig“ war an, bevor ein Hörwerk begann. */
    private var restoreShuffle = false
    /** Zuletzt selbst gesetzte Geschwindigkeit; eine andere hat der Nutzer gewählt. */
    private var appliedSpeed = 1f
    /** Für Musik gewählt; gilt über Titel hinweg, bis der Dienst endet, und wird nicht gespeichert. Hörwerke haben ihre eigene. */
    private var musicSpeed = 1f

    fun attach() {
        player.addListener(this)
        player.currentMediaItem?.let { enter(it, player.currentMediaItemIndex, manual = false) }
        if (player.isPlaying) startTicker()
    }

    fun detach() {
        cancelPrompt()
        saveCurrent(commit = true)
        store.flush()
        ticker?.cancel()
        player.removeListener(this)
        currentWork.value = null
    }

    override fun onMediaItemTransition(mediaItem: MediaItem?, reason: Int) {
        val manual = reason != Player.MEDIA_ITEM_TRANSITION_REASON_AUTO && reason != Player.MEDIA_ITEM_TRANSITION_REASON_REPEAT
        cancelPrompt()
        val nextWork = mediaItem?.let(::infoOf)?.work.orEmpty()
        val cur = current
        // Zufällig folgt auf Musik kein Kapitel mitten aus einem Hörwerk.
        if (!manual && nextWork.isNotEmpty() && cur == null && player.shuffleModeEnabled && player.hasNextMediaItem() && hasMusic()) {
            player.seekToNextMediaItem()
            return
        }
        if (cur != null && cur.info.work != nextWork) leave(nextWork)
        if (mediaItem == null || nextWork.isEmpty()) {
            current = null
            currentWork.value = null
            applySpeed(if (mediaItem != null && RadioStation.isRadio(mediaItem.mediaId)) 1f else musicSpeed)
            if (restoreShuffle) { restoreShuffle = false; player.shuffleModeEnabled = true }
            return
        }
        enter(mediaItem, player.currentMediaItemIndex, manual)
    }

    private fun applySpeed(speed: Float) {
        appliedSpeed = speed
        player.setPlaybackSpeed(speed)
    }

    private fun applySpeed(cur: Current) =
        applySpeed(if (cur.info.musicTrack && musicNormalSpeed()) 1f else safeSpeed(cur.speed))

    /** Der Nutzer hat die Geschwindigkeit geändert: fürs Werk merken, bei Musik bis zum Beenden, bei einem Lied in normaler Geschwindigkeit nur für dieses. */
    override fun onPlaybackParametersChanged(playbackParameters: PlaybackParameters) {
        // Der aktuelle Wert statt des gemeldeten: Meldungen können sich überholen, wenn zwei Titel schnell wechseln.
        val speed = player.playbackParameters.speed
        if (abs(speed - appliedSpeed) < 0.001f) return
        appliedSpeed = speed
        val cur = current
        if (cur == null) {
            // Nach dem Ende eines Hörwerks steht es noch im Player; seine Geschwindigkeit gilt nicht für Musik.
            if (currentWork.value == null) musicSpeed = safeSpeed(speed.toDouble())
            return
        }
        if (cur.info.musicTrack && musicNormalSpeed()) return
        cur.speed = speed.toDouble()
        val record = store.find(cur.info.work, cur.info.workAlt)?.takeIf { it.isInProgress } ?: return
        store.setLocal(record.copy(speed = cur.speed), commit = !player.isPlaying)
    }

    /** Hörwerke laufen in ihrer Reihenfolge. */
    override fun onShuffleModeEnabledChanged(shuffleModeEnabled: Boolean) {
        if (shuffleModeEnabled && current != null) {
            restoreShuffle = true
            player.shuffleModeEnabled = false
        }
    }

    override fun onPlayWhenReadyChanged(playWhenReady: Boolean, reason: Int) {
        if (!playWhenReady) {
            if (bridging) paused()
            return
        }
        pendingPrompt?.let { start ->
            pendingPrompt = null
            start()
            return
        }
        if (prompt.value == null) return
        // Das „Abspielen“, das zum Öffnen des Albums gehört, kommt erst nach der Frage an; ein späteres ist die Antwort „Weiter“.
        if (now() - promptStartedMs < PROMPT_GRACE_MS) player.pause() else cancelPrompt()
    }

    /** Hält an und fragt; ohne Antwort geht es nach [PROMPT_MS] an der gemerkten Stelle weiter. */
    private fun startPrompt(pickedIndex: Int, positionMs: Long) {
        player.pause()
        promptStartedMs = now()
        val meta = player.currentMediaItem?.mediaMetadata
        prompt.value = ResumePrompt(
            workTitle = meta?.albumTitle?.toString().orEmpty(), trackTitle = meta?.title?.toString().orEmpty(),
            positionMs = positionMs, endsAtMs = promptStartedMs + PROMPT_MS,
            onContinue = { cancelPrompt(); player.play() },
            onRestart = {
                cancelPrompt()
                current?.let { cur ->
                    store.find(cur.info.work, cur.info.workAlt)?.let(store::setPrevious)
                    cur.touched = true
                }
                player.seekTo(pickedIndex, 0)
                player.play()
            },
        )
        promptJob = scope.launch {
            delay(PROMPT_MS)
            promptJob = null
            prompt.value?.onContinue?.invoke()
        }
    }

    private fun askOrGoOn(manual: Boolean, pickedIndex: Int, positionMs: Long) {
        if (!manual || !ask()) return
        if (player.playWhenReady) startPrompt(pickedIndex, positionMs)
        else pendingPrompt = { startPrompt(pickedIndex, positionMs) }
    }

    private fun cancelPrompt() {
        pendingPrompt = null
        promptJob?.cancel()
        promptJob = null
        prompt.value = null
    }

    private fun hasMusic() = (0 until player.mediaItemCount).any { infoOf(player.getMediaItemAt(it)) == null }

    override fun onIsPlayingChanged(isPlaying: Boolean) {
        if (isPlaying) {
            bridging = false
            if (ticker?.isActive != true) startTicker()
        } else if (loopJumping()) bridging = true
        else paused()
    }

    /** Pause, Anruf, Kopfhörer abgezogen, Ende der Warteschlange. */
    private fun paused() {
        bridging = false
        ticker?.cancel()
        if (player.playbackState == Player.STATE_ENDED) leave("") else saveCurrent(commit = true)
    }

    private fun enter(item: MediaItem, index: Int, manual: Boolean) {
        val input = inputOf(item) ?: return
        val info = infoOf(item) ?: return
        val work = info.work
        val cur = current
        val chosen = manual && takeChosenPosition()
        currentWork.value = info
        if (cur != null && cur.info.work == work) {
            // Nächstes Kapitel desselben Werks.
            val record = store.find(work, info.workAlt)?.takeIf { it.isInProgress }
            if (chosen && record != null && !continuesAt(record, info)) store.setPrevious(record)
            else if (manual && record != null && cur.trackListenedMs >= MIN_LISTENED_MS && cur.info.track != info.track) {
                store.setPrevious(recordOf(cur, record))
            }
            cur.info = info
            cur.index = index
            applySpeed(cur)
            cur.posMs = player.currentPosition.coerceAtLeast(0)
            cur.durMs = input.durationMs
            cur.trackListenedMs = 0
            // Der eigene Sprung zum gemerkten Kapitel ändert nichts, bis es läuft.
            cur.touched = cur.posMs < MIN_RESUME_MS
            if (record != null) saveCurrent(commit = false)
            return
        }
        val c = Current(info, index, durMs = input.durationMs)
        current = c
        ticksSinceSave = 0

        val record = store.find(work, info.workAlt)
        c.speed = safeSpeed(record?.speed).toDouble()
        applySpeed(c)
        if (player.shuffleModeEnabled) { restoreShuffle = true; player.shuffleModeEnabled = false }
        if (record == null || record.isExpired(now())) return
        if (chosen) {
            if (!continuesAt(record, info)) store.setPrevious(record)
            c.posMs = player.currentPosition.coerceAtLeast(0)
            c.listenedMs = MIN_LISTENED_MS
            return
        }
        val resumeMs = (record.posMs - ResumeRecord.rewindMs(now() - ResumeRecord.clockMs(record.t))).coerceAtLeast(0)

        if (record.isTrack(info.track, info.trackAlt)) {
            if (resumeMs < MIN_RESUME_MS || player.currentPosition > MIN_RESUME_MS) return
            c.posMs = resumeMs
            c.listenedMs = MIN_LISTENED_MS
            player.seekTo(resumeMs)
            askOrGoOn(manual, index, resumeMs)
            return
        }
        // Album/Ordner von vorn gestartet → weiter beim gemerkten Kapitel; ein gewähltes Kapitel spielt dieses Kapitel.
        if (!manual) return
        if (!isFirstIndexOfWork(info, index)) {
            store.setPrevious(record)
            return
        }
        val target = indexOfTrack(info, record)
        if (target < 0 || target == index) return
        c.listenedMs = MIN_LISTENED_MS
        player.seekTo(target, resumeMs)
        askOrGoOn(manual, index, resumeMs)
    }

    /** Ob der gewählte Start an der gemerkten Stelle weitermacht, statt woanders hinzuspringen. */
    private fun continuesAt(record: ResumeRecord, info: WorkInfo) =
        record.isTrack(info.track, info.trackAlt) && (player.currentPosition > 0 || record.posMs < MIN_RESUME_MS)

    private fun leave(nextWork: String) {
        val cur = current ?: return
        val nearEnd = cur.durMs > 0 && (cur.durMs - cur.posMs <= NEAR_END_MS || cur.posMs >= NEAR_END_RATIO * cur.durMs)
        if (nearEnd && nextWork != cur.info.work) {
            val nextIndex = (cur.index + 1 until player.mediaItemCount).firstOrNull { isInWork(it, cur.info) }
            val existing = store.find(cur.info.work, cur.info.workAlt)
            if (nextIndex != null) {
                // Kapitel zu Ende, danach kam etwas anderes: beim nächsten Kapitel weitermachen.
                cur.info = infoOf(player.getMediaItemAt(nextIndex)) ?: cur.info
                cur.posMs = 0
                cur.durMs = 0
                cur.touched = true
                saveCurrent(commit = true)
            } else if (existing?.isInProgress == true || cur.listenedMs >= MIN_LISTENED_MS) {
                store.setLocal(
                    recordOf(cur, existing).copy(state = ResumeRecord.STATE_FINISHED),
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
        if (!cur.touched) return
        val existing = store.find(cur.info.work, cur.info.workAlt)
        val hasRecord = existing?.isInProgress == true
        if (!hasRecord && cur.listenedMs < MIN_LISTENED_MS) return
        if (hasRecord && !commit && existing!!.track == cur.info.track && existing.posMs == cur.posMs) return
        store.setLocal(
            recordOf(cur, existing).copy(state = ResumeRecord.STATE_IN_PROGRESS),
            commit,
        )
    }

    /** Neuer Stand des Werks; behält den Schlüssel, unter dem es gespeichert ist, und die Felder neuerer Versionen. */
    private fun recordOf(cur: Current, existing: ResumeRecord?): ResumeRecord =
        (existing ?: ResumeRecord(cur.info.work, cur.info.kind, cur.info.track, workAlt = cur.info.workAlt)).copy(
            kind = cur.info.kind, track = cur.info.track, trackAlt = cur.info.trackAlt, posMs = cur.posMs, trackDurMs = cur.durMs,
            speed = cur.speed,
        )

    private fun startTicker() {
        ticker?.cancel()
        ticker = scope.launch {
            while (isActive) {
                delay(TICK_MS)
                if (bridging) continue
                val cur = current ?: continue
                cur.posMs = player.currentPosition.coerceAtLeast(0)
                if (player.duration > 0) cur.durMs = player.duration
                cur.listenedMs += TICK_MS
                cur.trackListenedMs += TICK_MS
                cur.touched = true
                if (++ticksSinceSave >= TICKS_PER_SAVE) {
                    ticksSinceSave = 0
                    saveCurrent(commit = false)
                    store.flush()
                }
            }
        }
    }

    private fun infoOf(item: MediaItem): WorkInfo? {
        if (!enabled()) return null
        val input = inputOf(item) ?: return null
        return resolver().resolve(input) { (0 until player.mediaItemCount).mapNotNull { inputOf(player.getMediaItemAt(it)) } }
    }

    private fun isInWork(index: Int, info: WorkInfo) = inputOf(player.getMediaItemAt(index))?.let { resolver().isSameWork(it, info) } ?: false

    private fun isFirstIndexOfWork(info: WorkInfo, index: Int) = (0 until index).none { isInWork(it, info) }

    private fun indexOfTrack(info: WorkInfo, record: ResumeRecord) = (0 until player.mediaItemCount).firstOrNull { i ->
        val input = inputOf(player.getMediaItemAt(i))
        input != null && record.isTrack(WorkKey.songKey(input), WorkKey.metaKey(input)) && isInWork(i, info)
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
        const val PROMPT_MS = 5_000L
        private const val PROMPT_GRACE_MS = 1_000L

        /** Extras, die `Song.toMediaItem()` mitgibt, damit MediaStore-Flags erkannt werden; Dateiname und Ordner stehen in [ItemFiles]. */
        const val EXTRA_IS_PODCAST = "is_podcast"
        const val EXTRA_IS_AUDIOBOOK = "is_audiobook"
        const val EXTRA_DURATION_MS = "duration_ms"

        fun defaultInput(item: MediaItem): WorkInput {
            val m = item.mediaMetadata
            val extras = m.extras
            val names = ItemFiles.of(item.mediaId)
            return WorkInput(
                title = m.title?.toString().orEmpty(),
                album = m.albumTitle?.toString().orEmpty(),
                albumArtist = m.albumArtist?.toString().orEmpty(),
                artist = m.artist?.toString().orEmpty(),
                genre = m.genre?.toString().orEmpty(),
                track = m.trackNumber ?: 0,
                disc = m.discNumber ?: 0,
                durationMs = extras?.getLong(EXTRA_DURATION_MS) ?: 0,
                fileName = names?.displayName.orEmpty().ifEmpty { item.localConfiguration?.uri?.lastPathSegment.orEmpty() },
                folder = names?.relativePath.orEmpty().trimEnd('/'),
                isPodcast = extras?.getBoolean(EXTRA_IS_PODCAST) ?: false,
                isAudiobook = extras?.getBoolean(EXTRA_IS_AUDIOBOOK) ?: false,
            )
        }
    }
}
