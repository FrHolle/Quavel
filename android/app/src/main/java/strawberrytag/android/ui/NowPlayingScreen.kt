package strawberrytag.android.ui

import android.content.ContentUris
import android.net.Uri
import android.os.Build
import android.provider.MediaStore
import android.widget.Toast
import android.os.SystemClock
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.animateDpAsState
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.background
import androidx.compose.foundation.basicMarquee
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.gestures.detectVerticalDragGestures
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.displayCutout
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Bedtime
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.Favorite
import androidx.compose.material.icons.rounded.FavoriteBorder
import androidx.compose.material.icons.rounded.Loop
import androidx.compose.material.icons.rounded.Lyrics
import androidx.compose.material.icons.rounded.MoreVert
import androidx.compose.material.icons.rounded.Pause
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.QueueMusic
import androidx.compose.material.icons.rounded.Repeat
import androidx.compose.material.icons.rounded.RepeatOne
import androidx.compose.material.icons.rounded.Sell
import androidx.compose.material.icons.rounded.Shuffle
import androidx.compose.material.icons.rounded.SkipNext
import androidx.compose.material.icons.rounded.Speed
import androidx.compose.material.icons.rounded.SkipPrevious
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.FilledTonalIconButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButtonDefaults
import androidx.compose.material3.IconToggleButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.ui.unit.sp
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.foundation.text.TextAutoSize
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.blur
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.rotate
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.foundation.layout.offset
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.media3.common.Player
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import java.text.DateFormat
import java.util.Date
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.server.sync.ServerContent
import strawberrytag.android.server.sync.ServerSync
import strawberrytag.android.R
import strawberrytag.android.analyzer.AnalyzerStyle
import strawberrytag.android.data.Song
import strawberrytag.android.data.formatDuration
import strawberrytag.android.lyrics.LyricsPanel
import strawberrytag.android.playback.PlaybackService
import strawberrytag.android.playback.PlayerConnection
import strawberrytag.android.playback.PlayerState
import strawberrytag.android.playback.sleepLeft
import strawberrytag.android.resume.AppResume
import strawberrytag.android.sync.AppSync
import kotlin.math.abs
import kotlin.math.roundToInt

/** Inhalts-URI eines MediaStore-Titels aus der Media-ID; null für Titel vom Server (negative IDs). */
fun artworkUriFor(mediaId: String?): Uri? = mediaId?.toLongOrNull()?.takeIf { it > 0 }?.let {
    ContentUris.withAppendedId(MediaStore.Audio.Media.getContentUri(MediaStore.VOLUME_EXTERNAL), it)
}

private enum class Panel { Cover, Lyrics }

/** Sterne und Zähler des Servers; die Zähler sind nur zu lesen. */
@Composable
private fun ServerStars(info: ServerSync.TrackInfo, canRate: Boolean) = Column(horizontalAlignment = Alignment.CenterHorizontally) {
    if (canRate) RatingStars(info.stars / 5.0, { ServerSync.rate(info.id, (it * 5).roundToInt()) })
    if (info.playCount > 0) Text(
        pluralStringResource(R.plurals.server_play_count, info.playCount, info.playCount) +
            if (info.playedMs > 0) " · " + DateFormat.getDateInstance(DateFormat.MEDIUM).format(Date(info.playedMs)) else "",
        style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
    )
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun NowPlayingScreen(
    state: PlayerState,
    player: PlayerConnection,
    currentSong: Song?,
    spinningDisc: Boolean,
    onSpinningDiscChange: (Boolean) -> Unit,
    /** Analyzer im Cover zeigen. */
    analyzer: AnalyzerStyle,
    onCollapse: () -> Unit,
    onEditTags: (Song) -> Unit,
    /** Fehlt bei Dateien, die nicht in der Bibliothek stehen. */
    track: TrackUi? = null,
) {
    val uri = artworkUriFor(state.current?.mediaId) ?: state.current?.uri
    var panel by remember { mutableStateOf(Panel.Cover) }
    var showQueue by remember { mutableStateOf(false) }
    var menu by remember { mutableStateOf(false) }
    val animations = rememberSystemAnimations()
    var sleepMenu by remember { mutableStateOf(false) }
    var loopMenu by remember { mutableStateOf(false) }
    val loop by PlaybackService.abLoopRange.collectAsState()
    val context = LocalContext.current
    val resources = LocalResources.current
    var toast by remember { mutableStateOf<Toast?>(null) }
    // Beim schnellen Tippen gilt nur die letzte Meldung.
    val say = { text: Int ->
        toast?.cancel()
        toast = Toast.makeText(context, resources.getString(text), Toast.LENGTH_SHORT).also { it.show() }
    }
    // Kein Toast: Der zeigt höchstens zwei Zeilen, bei großer Schrift fehlte das Ende des Hinweises.
    val hints = remember { SnackbarHostState() }
    val hintScope = rememberCoroutineScope()
    val explainRepeat = { mode: Int ->
        hints.currentSnackbarData?.dismiss()
        hintScope.launch { hints.showSnackbar(resources.getString(repeatModeHint(mode))) }
    }
    var speedDialog by remember { mutableStateOf(false) }
    val spokenWork by AppResume.currentWork.collectAsState()
    // Ohne Länge, Springen, Tempo und Liedtext.
    val radio = state.radio
    val alone = radio != null && state.queue.size < 2
    LaunchedEffect(radio != null) { if (radio != null) panel = Panel.Cover }
    val colors = MaterialTheme.colorScheme
    // Im Querformat bliebe über der Bedienung kein Platz für das Cover.
    val beside = rememberCompactHeight() && rememberWideWindow()
    val stats by AppSync.stats.collectAsState()
    // Nicht bei Hörwerken; Titel vom Server zeigen dessen Bewertung, falls eingeschaltet.
    val serverInfo by ServerSync.track.collectAsState()
    val serverSync by ServerSync.status.collectAsState()
    val serverId = state.current?.uri?.let(ServerAccess::trackId)
    val stars: (@Composable () -> Unit)? = serverInfo?.takeIf { it.id == serverId && spokenWork == null }?.let { info ->
        { ServerStars(info, ServerContent.Ratings in serverSync.active) }
    } ?: currentSong?.takeIf { spokenWork == null }?.let { song ->
        { RatingStars(stats[song.id]?.rating ?: 0.0, { AppSync.rate(listOf(song.id), it) }) }
    }

    Box(
        Modifier
            .fillMaxSize()
            .background(colors.background)
            .pointerInput(Unit) {
                var total = 0f
                detectVerticalDragGestures(onDragStart = { total = 0f }, onDragEnd = { if (total > 220f) onCollapse() }) { _, d -> total += d }
            },
    ) {
        // Verschwommenes Cover als Stimmung im Hintergrund.
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            ArtworkImage(
                uri, Modifier.fillMaxSize().blur(80.dp).graphicsLayer { alpha = 0.45f },
                shape = RoundedCornerShape(0.dp), sizePx = 256, data = state.artworkData,
            )
        }
        Box(Modifier.fillMaxSize().background(coverGradient(colors.primaryContainer.copy(alpha = 0.55f), colors.background.copy(alpha = 0.92f))))

        val header = @Composable {
            Row(Modifier.fillMaxWidth().padding(top = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                IconButton(onClick = onCollapse) { Icon(Icons.Rounded.ExpandMore, stringResource(R.string.collapse)) }
                Column(Modifier.weight(1f), horizontalAlignment = Alignment.CenterHorizontally) {
                    Text(stringResource(R.string.now_playing_header), style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant, letterSpacing = MaterialTheme.typography.labelSmall.letterSpacing * 2)
                    Text(radio?.name ?: state.album, style = MaterialTheme.typography.labelLarge, maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
                Box {
                    IconButton(onClick = { menu = true }) { Icon(Icons.Rounded.MoreVert, stringResource(R.string.more)) }
                    DropdownMenu(menu, { menu = false }) {
                        // Bei wenig Höhe ist unter dem Titel kein Platz dafür.
                        if (beside) stars?.invoke()
                        DropdownMenuItem(
                            text = { Text(if (spinningDisc) stringResource(R.string.square_cover) else stringResource(R.string.spinning_cover)) },
                            onClick = { onSpinningDiscChange(!spinningDisc); menu = false },
                        )
                        DropdownMenuItem(text = { Text(stringResource(R.string.sleep_timer)) }, onClick = { menu = false; sleepMenu = true })
                        track?.onAddToPlaylist?.let { add ->
                            DropdownMenuItem(text = { Text(stringResource(R.string.add_to_playlist_menu)) }, onClick = { menu = false; add() })
                        }
                    }
                }
            }
        }
        val panelBox = @Composable { modifier: Modifier ->
            Box(modifier, contentAlignment = Alignment.Center) {
                AnimatedContent(panel, transitionSpec = { fadeIn(tween(250)) togetherWith fadeOut(tween(250)) }, label = "panel") { p ->
                    when (p) {
                        Panel.Cover -> SwipeCover(
                            uri = uri, data = state.artworkData, playing = state.isPlaying, spinning = spinningDisc, analyzer = analyzer,
                            onNext = { if (!alone) player.next() }, onPrevious = { if (!alone) player.previous() }, onTap = { if (radio == null) panel = Panel.Lyrics },
                        )
                        Panel.Lyrics -> LyricsPanel(
                            song = currentSong, title = state.current?.title.orEmpty(), artist = state.current?.artist.orEmpty(),
                            album = state.album, durationMs = state.durationMs, positionMs = state.positionMs,
                            onTap = { panel = Panel.Cover }, onSeek = player::seekTo, spokenWork = spokenWork != null,
                        )
                    }
                }
            }
        }
        val controls = @Composable {
            // Titel und Tag-Knopf: Bearbeiten ist nur einen Tipp entfernt.
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    AnimatedContent(state.current?.title.orEmpty(), label = "title") { t ->
                        Text(t, style = MaterialTheme.typography.headlineSmall, maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = if (animations) Modifier.basicMarquee() else Modifier)
                    }
                    TextWithSource(state.current?.artist.orEmpty(), state.current?.uri, style = MaterialTheme.typography.titleMedium, color = colors.onSurfaceVariant, showSource = true)
                }
                if (track != null) {
                    IconButton(onClick = track.onToggleFavorite) {
                        Icon(
                            if (track.favorite) Icons.Rounded.Favorite else Icons.Rounded.FavoriteBorder,
                            if (track.favorite) stringResource(R.string.favorite_remove) else stringResource(R.string.favorite_add),
                            tint = if (track.favorite) colors.primary else colors.onSurfaceVariant,
                        )
                    }
                }
                if (currentSong != null) {
                    FilledTonalButton(onClick = { onEditTags(currentSong) }) {
                        Icon(Icons.Rounded.Sell, null, Modifier.size(18.dp))
                        Spacer(Modifier.width(6.dp))
                        Text(stringResource(R.string.tags))
                    }
                }
            }

            // Die Sterne haben rundherum schon Platz zum Antippen.
            if (!beside && stars != null) Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.Center) { stars() }
            else Spacer(Modifier.height(if (beside) 4.dp else 12.dp))
            if (radio != null) Box(Modifier.fillMaxWidth().height(36.dp), contentAlignment = Alignment.Center) { LiveLabel(state) }
            else WavySeekBar(
                state.progress, state.isPlaying, onSeek = { player.seekTo((it * state.durationMs).toLong()) },
                loopStart = loop.startMs?.let { fractionOf(it, state.durationMs) }, loopEnd = loop.endMs?.let { fractionOf(it, state.durationMs) },
            )
            // Immer so hoch wie mit der Anzeige der Geschwindigkeit, damit beim Umstellen nichts verrutscht.
            if (radio == null) Row(Modifier.fillMaxWidth().heightIn(min = speedResetHeight()), verticalAlignment = Alignment.CenterVertically) {
                Text(formatDuration(state.positionMs), style = MaterialTheme.typography.labelMedium, color = colors.onSurfaceVariant)
                Spacer(Modifier.weight(1f))
                if (spokenWork == null && state.speed != 1f) {
                    SpeedReset(state.speed, { player.setSpeed(1f) })
                    Spacer(Modifier.weight(1f))
                }
                Text(formatDuration(state.durationMs), style = MaterialTheme.typography.labelMedium, color = colors.onSurfaceVariant)
            }

            Spacer(Modifier.height(if (beside) 4.dp else 12.dp))
            Row(Modifier.fillMaxWidth(), horizontalArrangement = if (alone) Arrangement.Center else Arrangement.SpaceBetween, verticalAlignment = Alignment.CenterVertically) {
                // Hörwerke laufen immer in ihrer Reihenfolge.
                if (!alone) IconToggleButton(state.shuffle && spokenWork == null, { player.toggleShuffle() }, IconButtonDefaults.toggleableShapes(), enabled = spokenWork == null, colors = modeColors()) {
                    Icon(Icons.Rounded.Shuffle, stringResource(R.string.shuffle))
                }
                if (!alone) FilledTonalIconButton(player::previous, IconButtonDefaults.shapes(), Modifier.size(56.dp)) { Icon(Icons.Rounded.SkipPrevious, stringResource(R.string.previous), Modifier.size(32.dp)) }
                PlayButton(state.isPlaying, player::togglePlay)
                if (!alone) FilledTonalIconButton(player::next, IconButtonDefaults.shapes(), Modifier.size(56.dp)) { Icon(Icons.Rounded.SkipNext, stringResource(R.string.next), Modifier.size(32.dp)) }
                val repeatName = stringResource(repeatModeName(state.repeatMode))
                if (!alone) IconToggleButton(
                    state.repeatMode != Player.REPEAT_MODE_OFF, { player.cycleRepeat()?.let { explainRepeat(it) } }, IconButtonDefaults.toggleableShapes(),
                    Modifier.semantics { stateDescription = repeatName }, colors = modeColors(),
                ) {
                    Icon(if (state.repeatMode == Player.REPEAT_MODE_ONE) Icons.Rounded.RepeatOne else Icons.Rounded.Repeat, stringResource(R.string.repeat))
                }
            }

            Spacer(Modifier.height(if (beside) 4.dp else 16.dp))
            Row(
                Modifier.padding(bottom = 8.dp).fillMaxWidth().clip(RoundedCornerShape(28.dp)).background(colors.surfaceContainerHigh.copy(alpha = 0.7f)).padding(4.dp),
                horizontalArrangement = Arrangement.SpaceEvenly,
            ) {
                if (radio == null) BottomAction(Icons.Rounded.Lyrics, stringResource(R.string.lyrics), panel == Panel.Lyrics, Modifier.weight(1f)) { panel = if (panel == Panel.Lyrics) Panel.Cover else Panel.Lyrics }
                BottomAction(Icons.Rounded.QueueMusic, stringResource(R.string.queue), showQueue, Modifier.weight(1.35f)) { showQueue = true }
                if (radio == null) BottomAction(
                    Icons.Rounded.Speed, formatSpeed(state.speed), state.speed != 1f, Modifier.weight(1f),
                    description = stringResource(R.string.speed), stateText = formatSpeed(state.speed),
                ) { speedDialog = true }
                if (radio == null) Box(Modifier.weight(1f)) {
                    val from = loop.startMs?.let { formatDuration(it) }
                    val to = loop.endMs?.let { formatDuration(it) }
                    BottomAction(
                        Icons.Rounded.Loop, stringResource(R.string.ab_loop_short), from != null, Modifier.fillMaxWidth(),
                        description = stringResource(R.string.ab_loop),
                        stateText = when {
                            from == null -> stringResource(R.string.ab_loop_off)
                            to == null -> stringResource(R.string.ab_loop_only_start, from)
                            else -> stringResource(R.string.ab_loop_range, from, to)
                        },
                    ) { loopMenu = true }
                    DropdownMenu(loopMenu, { loopMenu = false }) {
                        Text(
                            stringResource(R.string.ab_loop_hint), Modifier.widthIn(max = 280.dp).padding(horizontal = 12.dp, vertical = 8.dp),
                            style = MaterialTheme.typography.bodySmall, color = colors.onSurfaceVariant,
                        )
                        // Bleibt nach A offen, damit B im richtigen Moment nur einen Tipp entfernt ist.
                        DropdownMenuItem(
                            text = { Text(stringResource(R.string.ab_loop_set_start)) },
                            trailingIcon = from?.let { { Text(it) } },
                            onClick = { if (!player.setLoopStart()) say(R.string.ab_loop_unavailable) },
                        )
                        DropdownMenuItem(
                            text = { Text(stringResource(R.string.ab_loop_set_end)) },
                            trailingIcon = to?.let { { Text(it) } },
                            onClick = { if (player.setLoopEnd()) loopMenu = false else say(R.string.ab_loop_too_short) },
                        )
                        DropdownMenuItem(
                            text = { Text(stringResource(R.string.ab_loop_remove)) },
                            enabled = from != null,
                            onClick = { player.clearLoop(); loopMenu = false },
                        )
                    }
                }
                Box(Modifier.weight(1f)) {
                    val atEnd by PlaybackService.sleepAtEnd.collectAsState()
                    val endText = stringResource(if (spokenWork != null) R.string.sleep_at_end_chapter else R.string.sleep_at_end_track)
                    val left = rememberSleepLeft()?.let { formatDuration(it) }
                    BottomAction(
                        Icons.Rounded.Bedtime, left ?: stringResource(if (atEnd) R.string.sleep_at_end_short else R.string.timer), left != null || atEnd, Modifier.fillMaxWidth(),
                        description = stringResource(R.string.timer), stateText = left?.let { stringResource(R.string.timer_left, it) } ?: if (atEnd) endText else stringResource(R.string.off),
                    ) { sleepMenu = true }
                    DropdownMenu(sleepMenu, { sleepMenu = false }) {
                        if (radio == null) DropdownMenuItem(text = { Text(endText) }, onClick = { player.sleepAtEnd(); sleepMenu = false })
                        // Im Debug-Build zusätzlich 1 Minute, zum Testen.
                        val debug = (LocalContext.current.applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE) != 0
                        (if (debug) listOf(1, 15, 30, 45, 60, 90) else listOf(15, 30, 45, 60, 90)).forEach { m ->
                            DropdownMenuItem(text = { Text(pluralStringResource(R.plurals.sleep_after, m, m)) }, onClick = { player.sleepIn(m); sleepMenu = false })
                        }
                        DropdownMenuItem(text = { Text(stringResource(R.string.sleep_off)) }, onClick = { player.sleepIn(null); sleepMenu = false })
                    }
                }
            }
        }

        val frame = Modifier.fillMaxSize().statusBarsPadding().navigationBarsPadding()
            .windowInsetsPadding(WindowInsets.displayCutout.only(WindowInsetsSides.Horizontal)).padding(horizontal = 24.dp)
        if (beside) {
            Row(frame, verticalAlignment = Alignment.CenterVertically) {
                panelBox(Modifier.weight(1f).fillMaxHeight().padding(vertical = 8.dp))
                Spacer(Modifier.width(24.dp))
                Column(Modifier.weight(1.3f), horizontalAlignment = Alignment.CenterHorizontally) {
                    header()
                    controls()
                }
            }
        } else {
            Column(frame, horizontalAlignment = Alignment.CenterHorizontally) {
                header()
                panelBox(Modifier.weight(1f).fillMaxWidth())
                controls()
            }
        }
        // Oben, damit der Hinweis die Bedienung nicht verdeckt.
        SnackbarHost(
            hints,
            Modifier.align(Alignment.TopCenter).statusBarsPadding()
                .windowInsetsPadding(WindowInsets.displayCutout.only(WindowInsetsSides.Horizontal)),
        )
    }

    if (speedDialog) SpeedDialog(state.speed, music = spokenWork == null, player::setSpeed) { speedDialog = false }

    if (showQueue) {
        // Immer ganz aufgeklappt, damit Meldung und unterer Rand beim Ziehen sichtbar sind.
        ModalBottomSheet(
            onDismissRequest = { showQueue = false },
            sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true),
            containerColor = colors.surfaceContainer,
        ) {
            QueueList(state.queue, state.currentIndex, player)
        }
    }
}

private fun fractionOf(ms: Long, durationMs: Long): Float? = if (durationMs > 0) (ms.toFloat() / durationMs).coerceIn(0f, 1f) else null

private fun repeatModeName(mode: Int): Int = when (mode) {
    Player.REPEAT_MODE_ONE -> R.string.repeat_track
    Player.REPEAT_MODE_ALL -> R.string.repeat_queue
    else -> R.string.repeat_off
}

private fun repeatModeHint(mode: Int): Int = when (mode) {
    Player.REPEAT_MODE_ONE -> R.string.repeat_track_hint
    Player.REPEAT_MODE_ALL -> R.string.repeat_queue_hint
    else -> R.string.repeat_off_hint
}

/** Farben für Zufall und Wiederholen: eingeschaltet ausgefüllt. */
@Composable
private fun modeColors() = IconButtonDefaults.iconToggleButtonColors(
    contentColor = MaterialTheme.colorScheme.onSurfaceVariant,
    checkedContainerColor = MaterialTheme.colorScheme.secondaryContainer, checkedContentColor = MaterialTheme.colorScheme.primary,
)

/** Restzeit des Sleep-Timers in Millisekunden, jede Sekunde neu; null ohne Timer. */
@Composable
private fun rememberSleepLeft(): Long? {
    val endsAt by PlaybackService.sleepEndsAt.collectAsState()
    val left by produceState(sleepLeft(endsAt, SystemClock.elapsedRealtime()), endsAt) {
        while (true) {
            val now = SystemClock.elapsedRealtime()
            value = sleepLeft(endsAt, now)
            val end = endsAt ?: break
            if (end <= now) break
            // Bis die nächste volle Sekunde anbricht.
            delay((end - now) % 1000 + 1)
        }
    }
    return left
}

/** Großer Knopf: abgerundetes Quadrat bei Pause, Kreis während der Wiedergabe. */
@Composable
internal fun PlayButton(playing: Boolean, onClick: () -> Unit) {
    val touch = remember { MutableInteractionSource() }
    val pressed by touch.collectIsPressedAsState()
    val corner by animateDpAsState(if (pressed) 16.dp else if (playing) 40.dp else 26.dp, MaterialTheme.motionScheme.fastSpatialSpec(), label = "corner")
    Surface(
        onClick = onClick,
        interactionSource = touch,
        shape = RoundedCornerShape(corner.coerceAtLeast(0.dp)),
        color = MaterialTheme.colorScheme.primary,
        contentColor = MaterialTheme.colorScheme.onPrimary,
        modifier = Modifier.size(80.dp),
    ) {
        Box(contentAlignment = Alignment.Center) {
            AnimatedContent(playing, label = "playIcon") { p ->
                Icon(if (p) Icons.Rounded.Pause else Icons.Rounded.PlayArrow, if (p) stringResource(R.string.pause) else stringResource(R.string.play), Modifier.size(40.dp))
            }
        }
    }
}

@Composable
private fun BottomAction(
    icon: androidx.compose.ui.graphics.vector.ImageVector, label: String, active: Boolean, modifier: Modifier = Modifier,
    /** Für Screenreader: ausführlicher Name statt [label] und aktueller Zustand. */
    description: String? = null,
    stateText: String? = null,
    onClick: () -> Unit,
) {
    val colors = MaterialTheme.colorScheme
    val background by animateColorAsState(if (active) colors.secondaryContainer else Color.Transparent, MaterialTheme.motionScheme.fastEffectsSpec(), label = "action")
    Column(
        modifier.clip(RoundedCornerShape(24.dp)).background(background).clickable(onClick = onClick)
            .semantics { if (stateText != null) stateDescription = stateText }
            // Schmaler Rand, damit fünf Knöpfe nebeneinander passen.
            .padding(horizontal = 4.dp, vertical = 6.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Icon(icon, null, tint = if (active) colors.onSecondaryContainer else colors.onSurfaceVariant)
        Text(
            label, if (description != null) Modifier.semantics { contentDescription = description } else Modifier, maxLines = 1, overflow = TextOverflow.Ellipsis,
            // Bei großer Systemschrift nur so groß, wie die Beschriftung in den Knopf passt.
            autoSize = TextAutoSize.StepBased(minFontSize = with(LocalDensity.current) { 10.dp.toSp() }, maxFontSize = MaterialTheme.typography.labelSmall.fontSize, stepSize = 0.5.sp),
            style = MaterialTheme.typography.labelSmall, color = if (active) colors.onSecondaryContainer else colors.onSurfaceVariant,
        )
    }
}

/** Cover mit Wischen für nächsten/vorigen Titel; wahlweise als sich drehende CD wie im Desktop-Miniplayer. */
@Composable
internal fun SwipeCover(
    uri: Uri?, data: ByteArray?, playing: Boolean, spinning: Boolean, analyzer: AnalyzerStyle,
    onNext: () -> Unit, onPrevious: () -> Unit, onTap: (() -> Unit)?,
) {
    val offset = remember { Animatable(0f) }
    val scope = rememberCoroutineScope()
    val rotation = remember { Animatable(0f) }
    LaunchedEffect(playing, spinning) {
        if (!spinning) { rotation.snapTo(0f); return@LaunchedEffect }
        // Eine Umdrehung in 6 Sekunden, bei Pause bleibt die Scheibe stehen.
        while (playing) {
            rotation.animateTo(rotation.value + 360f, tween(6000, easing = LinearEasing))
            rotation.snapTo(rotation.value % 360f)
        }
    }
    val corner by animateDpAsState(if (spinning) 1000.dp else 28.dp, tween(500), label = "coverShape")
    val scale by androidx.compose.animation.core.animateFloatAsState(if (playing) 1f else 0.9f, spring(dampingRatio = 0.6f), label = "scale")
    Box(
        Modifier
            // Ohne fillMaxWidth, damit sich das Quadrat auch nach der Höhe richtet.
            .aspectRatio(1f)
            .offset { IntOffset(offset.value.roundToInt(), 0) }
            .graphicsLayer { scaleX = scale; scaleY = scale; alpha = 1f - (abs(offset.value) / 900f).coerceIn(0f, 0.6f) }
            .pointerInput(Unit) {
                detectHorizontalDragGestures(
                    onDragEnd = {
                        val v = offset.value
                        scope.launch {
                            if (abs(v) > size.width / 4f) { if (v < 0) onNext() else onPrevious() }
                            offset.animateTo(0f, spring(dampingRatio = 0.7f))
                        }
                    },
                ) { _, d -> scope.launch { offset.snapTo(offset.value + d) } }
            }
            .then(if (onTap != null) Modifier.clickable(onClick = onTap) else Modifier),
        contentAlignment = Alignment.Center,
    ) {
        PlayerArtwork(
            uri, data, playing,
            animated = !spinning,
            modifier = Modifier.fillMaxSize().rotate(rotation.value),
            shape = RoundedCornerShape(corner),
            sizePx = 1024,
        )
        // Neben dem Cover statt darin, damit sich die Balken nicht mit der Scheibe drehen.
        if (analyzer != AnalyzerStyle.Off) AnalyzerOverlay(analyzer, playing, round = spinning, Modifier.fillMaxSize().clip(RoundedCornerShape(corner)))
        if (spinning) {
            // Mittelloch der Scheibe.
            Box(Modifier.size(28.dp).clip(CircleShape).background(MaterialTheme.colorScheme.background))
        }
    }
}
