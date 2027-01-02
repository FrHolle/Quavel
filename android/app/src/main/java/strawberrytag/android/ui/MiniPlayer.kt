package strawberrytag.android.ui

import androidx.compose.animation.AnimatedContent
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.gestures.detectVerticalDragGestures
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Pause
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.SkipNext
import androidx.compose.material3.FilledIconButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButtonDefaults
import androidx.compose.material3.LinearWavyProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.ui.res.stringResource
import strawberrytag.android.R
import strawberrytag.android.playback.PlayerConnection
import strawberrytag.android.playback.PlayerState
import strawberrytag.android.resume.AppResume

/** Schwebende Leiste über der Navigation; Tippen oder nach oben wischen öffnet den Player, seitlich wischen springt. */
@Composable
fun MiniPlayer(state: PlayerState, player: PlayerConnection, onExpand: () -> Unit, modifier: Modifier = Modifier, compact: Boolean = false) {
    val entry = state.current ?: return
    val spokenWork by AppResume.currentWork.collectAsState()
    // Ein einzelner Sender hat nichts, wohin man springen könnte.
    val alone = state.radio != null && state.queue.size < 2
    Surface(
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = 10.dp, vertical = if (compact) 4.dp else 6.dp)
            .pointerInput(Unit) {
                var dy = 0f
                detectVerticalDragGestures(onDragStart = { dy = 0f }, onDragEnd = { if (dy < -60f) onExpand() }) { _, d -> dy += d }
            }
            .pointerInput(alone) {
                var dx = 0f
                detectHorizontalDragGestures(onDragStart = { dx = 0f }, onDragEnd = {
                    if (alone) return@detectHorizontalDragGestures
                    if (dx < -120f) player.next() else if (dx > 120f) player.previous()
                }) { _, d -> dx += d }
            }
            .clickable(onClick = onExpand),
        shape = RoundedCornerShape(22.dp),
        color = MaterialTheme.colorScheme.surfaceContainerHigh,
        tonalElevation = 6.dp,
        shadowElevation = 8.dp,
    ) {
        Column {
            Row(Modifier.padding(horizontal = 8.dp, vertical = if (compact) 2.dp else 8.dp), verticalAlignment = Alignment.CenterVertically) {
                ArtworkImage(artworkUriFor(entry.mediaId) ?: entry.uri, Modifier.size(if (compact) 40.dp else 48.dp), RoundedCornerShape(14.dp), sizePx = 144, data = state.artworkData)
                Spacer(Modifier.width(12.dp))
                Column(Modifier.weight(1f)) {
                    AnimatedContent(entry.title, label = "miniTitle") { t ->
                        Text(t, maxLines = 1, overflow = TextOverflow.Ellipsis, fontWeight = FontWeight.SemiBold)
                    }
                    TextWithSource(entry.artist, entry.uri, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
                if (spokenWork == null && state.speed != 1f) {
                    SpeedReset(state.speed, { player.setSpeed(1f) }, Modifier.padding(horizontal = 8.dp))
                }
                FilledIconButton(
                    onClick = player::togglePlay,
                    shapes = IconButtonDefaults.shapes(shape = RoundedCornerShape(if (state.isPlaying) 24.dp else 14.dp), pressedShape = RoundedCornerShape(8.dp)),
                ) {
                    Icon(if (state.isPlaying) Icons.Rounded.Pause else Icons.Rounded.PlayArrow, if (state.isPlaying) stringResource(R.string.pause) else stringResource(R.string.play))
                }
                if (!alone) IconButton(onClick = player::next) { Icon(Icons.Rounded.SkipNext, stringResource(R.string.next)) }
            }
            if (state.radio != null) LiveLabel(state.isBuffering, Modifier.padding(start = 16.dp, bottom = if (compact) 4.dp else 8.dp))
            else Box(Modifier.padding(horizontal = 16.dp).padding(bottom = if (compact) 4.dp else 6.dp)) {
                val animations = rememberSystemAnimations()
                val stroke = with(LocalDensity.current) { Stroke(3.dp.toPx(), cap = StrokeCap.Round) }
                // Bei Pause eine gerade Linie.
                LinearWavyProgressIndicator(
                    progress = { state.progress },
                    modifier = Modifier.fillMaxWidth().height(8.dp),
                    stroke = stroke, trackStroke = stroke, stopSize = 0.dp,
                    amplitude = { if (state.isPlaying && animations) 1f else 0f },
                )
            }
        }
    }
}
