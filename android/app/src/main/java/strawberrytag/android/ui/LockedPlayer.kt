package strawberrytag.android.ui

import android.os.Build
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.basicMarquee
import androidx.compose.foundation.gestures.detectVerticalDragGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.displayCutout
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.LockOpen
import androidx.compose.material.icons.rounded.SkipNext
import androidx.compose.material.icons.rounded.SkipPrevious
import androidx.compose.material3.FilledTonalIconButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.blur
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import strawberrytag.android.AppModel
import strawberrytag.android.R
import strawberrytag.android.data.formatDuration
import strawberrytag.android.ui.theme.StrawberryTheme
import strawberrytag.android.ui.theme.seedFromCover

/**
 * Player über dem Sperrbildschirm. Bewusst eine eigene, kleine Ansicht: Warteschlange, Tags, Favoriten, Playlists und
 * Einstellungen gehören nicht hierher, weil das Gerät gesperrt bleibt.
 */
@Composable
fun LockedPlayer(app: AppModel, dark: Boolean, onDismiss: () -> Unit, onUnlock: () -> Unit) {
    val state by app.player.state.collectAsState()
    val player = app.player
    LaunchedEffect(state.connected, state.hasMedia) { if (state.connected && !state.hasMedia) onDismiss() }
    BackHandler(onBack = onDismiss)

    val uri = artworkUriFor(state.current?.mediaId) ?: state.current?.uri
    val coverBitmap = rememberArtwork(uri, 128, state.artworkData)
    val seed = remember(coverBitmap) { if (app.prefs.coverColors) seedFromCover(coverBitmap) else null }
    val spinning = remember { app.prefs.spinningDisc }
    val analyzer = remember { app.prefs.coverAnalyzer }
    val alone = state.radio != null && state.queue.size < 2

    StrawberryTheme(seed, dark) {
        val colors = MaterialTheme.colorScheme
        val animations = rememberSystemAnimations()
        val beside = rememberCompactHeight() && rememberWideWindow()
        // Surface gibt Text und Symbolen auch im dunklen Farbschema die passende Farbe.
        Surface(
            Modifier.fillMaxSize().pointerInput(Unit) {
                var total = 0f
                detectVerticalDragGestures(onDragStart = { total = 0f }, onDragEnd = { if (total > 220f) onDismiss() }) { _, d -> total += d }
            },
            color = colors.background,
        ) {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                ArtworkImage(
                    uri, Modifier.fillMaxSize().blur(80.dp).graphicsLayer { alpha = 0.45f },
                    shape = RoundedCornerShape(0.dp), sizePx = 256, data = state.artworkData,
                )
            }
            Box(Modifier.fillMaxSize().background(coverGradient(colors.primaryContainer.copy(alpha = 0.55f), colors.background.copy(alpha = 0.92f))))

            val header = @Composable {
                Row(Modifier.fillMaxWidth().padding(top = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                    IconButton(onClick = onDismiss) { Icon(Icons.Rounded.ExpandMore, stringResource(R.string.lock_player_dismiss)) }
                    Text(
                        state.radio?.name ?: state.album, Modifier.weight(1f), style = MaterialTheme.typography.labelLarge, maxLines = 1,
                        overflow = TextOverflow.Ellipsis, textAlign = androidx.compose.ui.text.style.TextAlign.Center,
                    )
                    IconButton(onClick = onUnlock) { Icon(Icons.Rounded.LockOpen, stringResource(R.string.lock_player_unlock)) }
                }
            }
            val cover = @Composable { modifier: Modifier ->
                Box(modifier, contentAlignment = Alignment.Center) {
                    SwipeCover(
                        uri = uri, data = state.artworkData, playing = state.isPlaying, spinning = spinning, analyzer = analyzer,
                        onNext = { if (!alone) player.next() }, onPrevious = { if (!alone) player.previous() }, onTap = null,
                    )
                }
            }
            val controls = @Composable {
                Text(
                    state.current?.title.orEmpty(), style = MaterialTheme.typography.headlineSmall, maxLines = 1, overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.fillMaxWidth().then(if (animations) Modifier.basicMarquee() else Modifier),
                )
                Text(
                    state.current?.artist.orEmpty(), Modifier.fillMaxWidth(), style = MaterialTheme.typography.titleMedium,
                    color = colors.onSurfaceVariant, maxLines = 1, overflow = TextOverflow.Ellipsis,
                )
                Spacer(Modifier.height(if (beside) 4.dp else 12.dp))
                if (state.radio != null) Box(Modifier.fillMaxWidth().height(36.dp), contentAlignment = Alignment.Center) { LiveLabel(state) }
                else {
                    WavySeekBar(state.progress, state.isPlaying, onSeek = { player.seekTo((it * state.durationMs).toLong()) })
                    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                        Text(formatDuration(state.positionMs), style = MaterialTheme.typography.labelMedium, color = colors.onSurfaceVariant)
                        Text(formatDuration(state.durationMs), style = MaterialTheme.typography.labelMedium, color = colors.onSurfaceVariant)
                    }
                }
                Spacer(Modifier.height(if (beside) 4.dp else 12.dp))
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(24.dp, Alignment.CenterHorizontally), verticalAlignment = Alignment.CenterVertically) {
                    if (!alone) FilledTonalIconButton(player::previous, IconButtonDefaults.shapes(), Modifier.size(56.dp)) { Icon(Icons.Rounded.SkipPrevious, stringResource(R.string.previous), Modifier.size(32.dp)) }
                    PlayButton(state.isPlaying, player::togglePlay)
                    if (!alone) FilledTonalIconButton(player::next, IconButtonDefaults.shapes(), Modifier.size(56.dp)) { Icon(Icons.Rounded.SkipNext, stringResource(R.string.next), Modifier.size(32.dp)) }
                }
                Spacer(Modifier.height(if (beside) 8.dp else 32.dp))
            }

            val frame = Modifier.fillMaxSize().statusBarsPadding().navigationBarsPadding()
                .windowInsetsPadding(WindowInsets.displayCutout.only(WindowInsetsSides.Horizontal)).padding(horizontal = 24.dp)
            if (beside) {
                Row(frame, verticalAlignment = Alignment.CenterVertically) {
                    cover(Modifier.weight(1f).fillMaxHeight().padding(vertical = 8.dp))
                    Spacer(Modifier.width(24.dp))
                    Column(Modifier.weight(1.3f), horizontalAlignment = Alignment.CenterHorizontally) {
                        header()
                        controls()
                    }
                }
            } else {
                Column(frame, horizontalAlignment = Alignment.CenterHorizontally) {
                    header()
                    cover(Modifier.weight(1f).fillMaxWidth())
                    controls()
                }
            }
        }
    }
}
