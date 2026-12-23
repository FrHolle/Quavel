package strawberrytag.android.ui

import android.content.ContentUris
import android.net.Uri
import android.os.Build
import android.provider.MediaStore
import androidx.compose.animation.AnimatedContent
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
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Bedtime
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.Favorite
import androidx.compose.material.icons.rounded.FavoriteBorder
import androidx.compose.material.icons.rounded.KeyboardArrowUp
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
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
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
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.foundation.layout.offset
import androidx.media3.common.Player
import kotlinx.coroutines.launch
import strawberrytag.android.data.Song
import strawberrytag.android.data.formatDuration
import strawberrytag.android.lyrics.LyricsPanel
import strawberrytag.android.playback.PlayerConnection
import strawberrytag.android.playback.PlayerState
import strawberrytag.android.resume.AppResume
import kotlin.math.abs
import kotlin.math.roundToInt

/** Inhalts-URI eines MediaStore-Titels aus der Media-ID; null für Titel vom Server (negative IDs). */
fun artworkUriFor(mediaId: String?): Uri? = mediaId?.toLongOrNull()?.takeIf { it > 0 }?.let {
    ContentUris.withAppendedId(MediaStore.Audio.Media.getContentUri(MediaStore.VOLUME_EXTERNAL), it)
}

private enum class Panel { Cover, Lyrics }

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun NowPlayingScreen(
    state: PlayerState,
    player: PlayerConnection,
    currentSong: Song?,
    spinningDisc: Boolean,
    onSpinningDiscChange: (Boolean) -> Unit,
    onCollapse: () -> Unit,
    onEditTags: (Song) -> Unit,
    /** Nur bei Titeln vom eigenen Server. */
    serverTrack: ServerTrackUi? = null,
) {
    val uri = artworkUriFor(state.current?.mediaId) ?: state.current?.uri
    var panel by remember { mutableStateOf(Panel.Cover) }
    var showQueue by remember { mutableStateOf(false) }
    var menu by remember { mutableStateOf(false) }
    var sleepMenu by remember { mutableStateOf(false) }
    var speedDialog by remember { mutableStateOf(false) }
    val spokenWork by AppResume.currentWork.collectAsState()
    val colors = MaterialTheme.colorScheme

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

        Column(
            Modifier.fillMaxSize().statusBarsPadding().navigationBarsPadding().padding(horizontal = 24.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            Row(Modifier.fillMaxWidth().padding(top = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                IconButton(onClick = onCollapse) { Icon(Icons.Rounded.ExpandMore, "Verkleinern") }
                Column(Modifier.weight(1f), horizontalAlignment = Alignment.CenterHorizontally) {
                    Text("WIRD GESPIELT", style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant, letterSpacing = MaterialTheme.typography.labelSmall.letterSpacing * 2)
                    Text(state.album, style = MaterialTheme.typography.labelLarge, maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
                Box {
                    IconButton(onClick = { menu = true }) { Icon(Icons.Rounded.MoreVert, "Mehr") }
                    DropdownMenu(menu, { menu = false }) {
                        DropdownMenuItem(
                            text = { Text(if (spinningDisc) "Eckiges Cover" else "Rundes Cover, dreht sich wie eine CD") },
                            onClick = { onSpinningDiscChange(!spinningDisc); menu = false },
                        )
                        DropdownMenuItem(text = { Text("Sleep-Timer …") }, onClick = { menu = false; sleepMenu = true })
                        if (serverTrack != null) {
                            DropdownMenuItem(text = { Text("Zur Playlist hinzufügen …") }, onClick = { menu = false; serverTrack.onAddToPlaylist() })
                        }
                    }
                    DropdownMenu(sleepMenu, { sleepMenu = false }) {
                        // Im Debug-Build zusätzlich 1 Minute, zum Testen.
                        val debug = (LocalContext.current.applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE) != 0
                        (if (debug) listOf(1, 15, 30, 45, 60, 90) else listOf(15, 30, 45, 60, 90)).forEach { m ->
                            DropdownMenuItem(text = { Text(if (m == 1) "Nach 1 Minute anhalten" else "Nach $m Minuten anhalten") }, onClick = { player.sleepIn(m); sleepMenu = false })
                        }
                        DropdownMenuItem(text = { Text("Timer aus") }, onClick = { player.sleepIn(null); sleepMenu = false })
                    }
                }
            }

            Box(Modifier.weight(1f).fillMaxWidth(), contentAlignment = Alignment.Center) {
                AnimatedContent(panel, transitionSpec = { fadeIn(tween(250)) togetherWith fadeOut(tween(250)) }, label = "panel") { p ->
                    when (p) {
                        Panel.Cover -> SwipeCover(
                            uri = uri, data = state.artworkData, playing = state.isPlaying, spinning = spinningDisc,
                            onNext = player::next, onPrevious = player::previous, onTap = { panel = Panel.Lyrics },
                        )
                        Panel.Lyrics -> LyricsPanel(
                            song = currentSong, title = state.current?.title.orEmpty(), artist = state.current?.artist.orEmpty(),
                            album = state.album, durationMs = state.durationMs, positionMs = state.positionMs,
                            onTap = { panel = Panel.Cover }, onSeek = player::seekTo, spokenWork = spokenWork != null,
                        )
                    }
                }
            }

            // Titel und Tag-Knopf: Bearbeiten ist nur einen Tipp entfernt.
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    AnimatedContent(state.current?.title.orEmpty(), label = "title") { t ->
                        Text(t, style = MaterialTheme.typography.headlineSmall, maxLines = 1, modifier = Modifier.basicMarquee())
                    }
                    TextWithSource(state.current?.artist.orEmpty(), state.current?.uri, style = MaterialTheme.typography.titleMedium, color = colors.onSurfaceVariant, showSource = true)
                }
                if (serverTrack != null) {
                    IconButton(onClick = serverTrack.onToggleFavorite) {
                        Icon(
                            if (serverTrack.favorite) Icons.Rounded.Favorite else Icons.Rounded.FavoriteBorder,
                            if (serverTrack.favorite) "Aus den Favoriten entfernen" else "Zu den Favoriten",
                            tint = if (serverTrack.favorite) colors.primary else colors.onSurfaceVariant,
                        )
                    }
                }
                if (currentSong != null) {
                    FilledTonalButton(onClick = { onEditTags(currentSong) }) {
                        Icon(Icons.Rounded.Sell, null, Modifier.size(18.dp))
                        Spacer(Modifier.width(6.dp))
                        Text("Tags")
                    }
                }
            }

            Spacer(Modifier.height(12.dp))
            WavySeekBar(state.progress, state.isPlaying, onSeek = { player.seekTo((it * state.durationMs).toLong()) })
            Row(Modifier.fillMaxWidth()) {
                Text(formatDuration(state.positionMs), style = MaterialTheme.typography.labelMedium, color = colors.onSurfaceVariant)
                Spacer(Modifier.weight(1f))
                Text(formatDuration(state.durationMs), style = MaterialTheme.typography.labelMedium, color = colors.onSurfaceVariant)
            }

            Spacer(Modifier.height(12.dp))
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween, verticalAlignment = Alignment.CenterVertically) {
                // Hörwerke laufen immer in ihrer Reihenfolge.
                IconButton(onClick = player::toggleShuffle, enabled = spokenWork == null) {
                    Icon(Icons.Rounded.Shuffle, "Zufall", tint = if (spokenWork != null) colors.onSurfaceVariant.copy(alpha = 0.3f) else if (state.shuffle) colors.primary else colors.onSurfaceVariant)
                }
                IconButton(onClick = player::previous, Modifier.size(56.dp)) { Icon(Icons.Rounded.SkipPrevious, "Zurück", Modifier.size(36.dp)) }
                PlayButton(state.isPlaying, player::togglePlay)
                IconButton(onClick = player::next, Modifier.size(56.dp)) { Icon(Icons.Rounded.SkipNext, "Weiter", Modifier.size(36.dp)) }
                IconButton(onClick = player::cycleRepeat) {
                    Icon(
                        if (state.repeatMode == Player.REPEAT_MODE_ONE) Icons.Rounded.RepeatOne else Icons.Rounded.Repeat, "Wiederholen",
                        tint = if (state.repeatMode != Player.REPEAT_MODE_OFF) colors.primary else colors.onSurfaceVariant,
                    )
                }
            }

            Spacer(Modifier.height(16.dp))
            Row(Modifier.fillMaxWidth().padding(bottom = 8.dp), horizontalArrangement = Arrangement.SpaceEvenly) {
                BottomAction(Icons.Rounded.Lyrics, "Songtext", panel == Panel.Lyrics) { panel = if (panel == Panel.Lyrics) Panel.Cover else Panel.Lyrics }
                BottomAction(Icons.Rounded.QueueMusic, "Warteschlange", showQueue) { showQueue = true }
                if (spokenWork != null) BottomAction(Icons.Rounded.Speed, formatSpeed(state.speed), state.speed != 1f) { speedDialog = true }
                BottomAction(Icons.Rounded.Bedtime, "Timer", false) { sleepMenu = true }
            }
        }
    }

    if (speedDialog) SpeedDialog(state.speed, player::setSpeed) { speedDialog = false }

    if (showQueue) {
        ModalBottomSheet(onDismissRequest = { showQueue = false }, containerColor = colors.surfaceContainer) {
            QueueList(state, player)
        }
    }
}

/** Großer Knopf: abgerundetes Quadrat bei Pause, Kreis während der Wiedergabe. */
@Composable
private fun PlayButton(playing: Boolean, onClick: () -> Unit) {
    val corner by animateDpAsState(if (playing) 40.dp else 26.dp, spring(dampingRatio = 0.55f), label = "corner")
    Surface(
        onClick = onClick,
        shape = RoundedCornerShape(corner),
        color = MaterialTheme.colorScheme.primary,
        contentColor = MaterialTheme.colorScheme.onPrimary,
        modifier = Modifier.size(80.dp),
    ) {
        Box(contentAlignment = Alignment.Center) {
            AnimatedContent(playing, label = "playIcon") { p ->
                Icon(if (p) Icons.Rounded.Pause else Icons.Rounded.PlayArrow, if (p) "Pause" else "Abspielen", Modifier.size(40.dp))
            }
        }
    }
}

@Composable
private fun BottomAction(icon: androidx.compose.ui.graphics.vector.ImageVector, label: String, active: Boolean, onClick: () -> Unit) {
    Column(
        Modifier.clip(RoundedCornerShape(16.dp)).clickable(onClick = onClick).padding(horizontal = 14.dp, vertical = 6.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Icon(icon, null, tint = if (active) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant)
        Text(label, style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
    }
}

/** Cover mit Wischen für nächsten/vorigen Titel; wahlweise als sich drehende CD wie im Desktop-Miniplayer. */
@Composable
private fun SwipeCover(
    uri: Uri?, data: ByteArray?, playing: Boolean, spinning: Boolean,
    onNext: () -> Unit, onPrevious: () -> Unit, onTap: () -> Unit,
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
            .fillMaxWidth()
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
            .clickable(onClick = onTap),
        contentAlignment = Alignment.Center,
    ) {
        PlayerArtwork(
            uri, data, playing,
            animated = !spinning,
            modifier = Modifier.fillMaxSize().rotate(rotation.value),
            shape = RoundedCornerShape(corner),
            sizePx = 1024,
        )
        if (spinning) {
            // Mittelloch der Scheibe.
            Box(Modifier.size(28.dp).clip(CircleShape).background(MaterialTheme.colorScheme.background))
        }
    }
}

@Composable
fun QueueList(state: PlayerState, player: PlayerConnection) {
    val listState = rememberLazyListState(initialFirstVisibleItemIndex = (state.currentIndex - 2).coerceAtLeast(0))
    Column(Modifier.fillMaxWidth().fillMaxHeightFraction()) {
        Text("Warteschlange · ${state.queue.size}", style = MaterialTheme.typography.titleLarge, modifier = Modifier.padding(horizontal = 20.dp, vertical = 8.dp))
        LazyColumn(state = listState) {
            itemsIndexed(state.queue, key = { i, e -> "$i-${e.mediaId}" }) { i, e ->
                val current = i == state.currentIndex
                Row(
                    Modifier.fillMaxWidth().clickable { player.skipTo(i) }.padding(horizontal = 16.dp, vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    ArtworkImage(artworkUriFor(e.mediaId) ?: e.uri, Modifier.size(44.dp), RoundedCornerShape(8.dp), sizePx = 128)
                    Spacer(Modifier.width(12.dp))
                    Column(Modifier.weight(1f)) {
                        Text(e.title, maxLines = 1, overflow = TextOverflow.Ellipsis, fontWeight = if (current) FontWeight.Bold else FontWeight.Normal, color = if (current) MaterialTheme.colorScheme.primary else Color.Unspecified)
                        TextWithSource(e.artist, e.uri, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                    }
                    if (i > 0) IconButton(onClick = { player.move(i, i - 1) }) { Icon(Icons.Rounded.KeyboardArrowUp, "Nach oben") }
                    IconButton(onClick = { player.removeAt(i) }) { Icon(Icons.Rounded.Close, "Entfernen") }
                }
            }
        }
    }
}

private fun Modifier.fillMaxHeightFraction() = this.height(560.dp)
