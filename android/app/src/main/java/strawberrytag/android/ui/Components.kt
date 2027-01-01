package strawberrytag.android.ui

import android.graphics.Bitmap
import android.net.Uri
import androidx.compose.animation.core.animateDpAsState
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.Cloud
import androidx.compose.material.icons.rounded.MusicNote
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.semantics.setProgress
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.progressBarRangeInfo
import androidx.compose.ui.semantics.ProgressBarRangeInfo
import androidx.compose.runtime.withFrameNanos
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ColorFilter
import androidx.compose.ui.graphics.ColorMatrix
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import strawberrytag.android.R
import strawberrytag.android.data.Artwork
import strawberrytag.android.data.ImageData
import strawberrytag.android.data.Song
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import strawberrytag.android.data.formatDuration
import kotlin.math.PI
import kotlin.math.sin

private val grayscale = ColorFilter.colorMatrix(ColorMatrix().apply { setToSaturation(0f) })

/** Lädt das Cover einer Datei (oder eingebettete Bilddaten) als Bitmap. */
@Composable
fun rememberArtwork(uri: Uri?, sizePx: Int = 512, data: ByteArray? = null): Bitmap? {
    val context = LocalContext.current
    val state = produceState<Bitmap?>(null, uri, data, Artwork.generation) {
        value = data?.let { withContext(Dispatchers.Default) { ImageData.decode(it, sizePx) } }
            ?: uri?.let { Artwork.load(context, it, sizePx) }
    }
    return state.value
}

@Composable
fun ArtworkImage(
    uri: Uri?,
    modifier: Modifier = Modifier,
    shape: Shape = RoundedCornerShape(12.dp),
    sizePx: Int = 256,
    data: ByteArray? = null,
    /** Ausgegraut, für Titel, die sich hier nicht abspielen lassen. */
    gray: Boolean = false,
) {
    val bitmap = rememberArtwork(uri, sizePx, data)
    Box(
        modifier.clip(shape).background(MaterialTheme.colorScheme.surfaceVariant),
        contentAlignment = Alignment.Center,
    ) {
        if (bitmap != null) {
            Image(
                bitmap.asImageBitmap(), null, Modifier.fillMaxSize(), contentScale = ContentScale.Crop,
                alpha = if (gray) 0.5f else 1f, colorFilter = if (gray) grayscale else null,
            )
        } else {
            Icon(Icons.Rounded.MusicNote, null, tint = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = if (gray) 0.3f else 0.6f))
        }
    }
}

@OptIn(ExperimentalFoundationApi::class)
@Composable
fun SongRow(
    song: Song,
    modifier: Modifier = Modifier,
    playing: Boolean = false,
    selected: Boolean = false,
    showArt: Boolean = true,
    /** 0 bis 1, siehe [RatingMark]. */
    rating: Double = 0.0,
    onClick: () -> Unit,
    onLongClick: () -> Unit = {},
    trailing: @Composable (() -> Unit)? = null,
) {
    val bg = if (selected) MaterialTheme.colorScheme.primaryContainer else if (playing) MaterialTheme.colorScheme.surfaceContainerHigh else Color.Transparent
    val corner by animateDpAsState(if (selected || playing) 24.dp else 14.dp, MaterialTheme.motionScheme.fastSpatialSpec(), label = "rowCorner")
    Row(
        modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(corner))
            .background(bg)
            .combinedClickable(onClick = onClick, onLongClick = onLongClick)
            .padding(horizontal = 12.dp, vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (showArt) {
            Box {
                ArtworkImage(song.uri, Modifier.size(48.dp), RoundedCornerShape(10.dp), sizePx = 144)
                if (selected) Icon(
                    Icons.Rounded.CheckCircle, null,
                    Modifier.align(Alignment.Center), tint = MaterialTheme.colorScheme.primary,
                )
            }
        } else {
            Text(
                if (song.track > 0) song.track.toString() else "–",
                Modifier.width(32.dp),
                style = MaterialTheme.typography.labelLarge,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        Spacer(Modifier.width(14.dp))
        Column(Modifier.weight(1f)) {
            Text(
                song.title, maxLines = 1, overflow = TextOverflow.Ellipsis,
                style = MaterialTheme.typography.bodyLarge,
                fontWeight = if (playing) FontWeight.Bold else FontWeight.Medium,
                color = if (playing) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface,
            )
            TextWithSource(
                listOf(song.artist, song.album).filter { it.isNotBlank() }.joinToString(" · "), song.uri,
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        RatingMark(rating, Modifier.padding(start = 8.dp, end = 8.dp))
        Text(formatDuration(song.durationMs), style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        trailing?.invoke()
    }
}

/**
 * Wellige Fortschrittsleiste: der gespielte Teil schwingt während der Wiedergabe, der Rest ist eine ruhige Linie.
 * Tippen und Ziehen springt im Titel.
 */
@Composable
fun WavySeekBar(
    progress: Float,
    playing: Boolean,
    onSeek: (Float) -> Unit,
    modifier: Modifier = Modifier,
    height: Dp = 36.dp,
    /** Anfang und Ende der A-B-Schleife als Anteil des Titels. */
    loopStart: Float? = null,
    loopEnd: Float? = null,
    loopColor: Color = MaterialTheme.colorScheme.tertiary,
    color: Color = MaterialTheme.colorScheme.primary,
    track: Color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.18f),
) {
    var dragging by remember { mutableStateOf(false) }
    var dragValue by remember { mutableFloatStateOf(0f) }
    val shown = if (dragging) dragValue else progress
    val amplitude by animateFloatAsState(if (playing && !dragging) 1f else 0f, tween(400), label = "amp")
    // Die Welle läuft nur beim Abspielen; bei Pause und bei „Animationen entfernen“ steht sie und kostet keinen Strom.
    val phase = remember { mutableFloatStateOf(0f) }
    val moving = playing && rememberSystemAnimations()
    LaunchedEffect(moving) {
        if (!moving) return@LaunchedEffect
        var last = withFrameNanos { it }
        while (true) withFrameNanos { now ->
            phase.floatValue = (phase.floatValue + (now - last) / 1.6e9f * 2 * PI.toFloat()) % (2 * PI.toFloat())
            last = now
        }
    }
    val seek by rememberUpdatedState(onSeek)
    val density = LocalDensity.current
    Canvas(
        modifier
            .fillMaxWidth()
            .height(height)
            .semantics {
                progressBarRangeInfo = ProgressBarRangeInfo(progress.takeIf { it.isFinite() }?.coerceIn(0f, 1f) ?: 0f, 0f..1f)
                setProgress { seek(it.coerceIn(0f, 1f)); true }
            }
            .pointerInput(Unit) {
                detectTapGestures { seek((it.x / size.width).coerceIn(0f, 1f)) }
            }
            .pointerInput(Unit) {
                detectHorizontalDragGestures(
                    onDragStart = { dragging = true; dragValue = (it.x / size.width).coerceIn(0f, 1f) },
                    onDragEnd = { dragging = false; seek(dragValue) },
                    onDragCancel = { dragging = false },
                ) { change, _ -> dragValue = (change.position.x / size.width).coerceIn(0f, 1f) }
            },
    ) {
        val stroke = with(density) { 4.dp.toPx() }
        val amp = with(density) { 3.5.dp.toPx() } * amplitude
        val wavelength = with(density) { 28.dp.toPx() }
        val cy = size.height / 2
        val x = size.width * shown
        if (loopStart != null) {
            val half = stroke * 2.8f
            val a = size.width * loopStart
            if (loopEnd != null) {
                drawRect(loopColor.copy(alpha = 0.25f), Offset(a, cy - half), Size(size.width * loopEnd - a, half * 2))
            }
            listOfNotNull(loopStart, loopEnd).forEach {
                drawLine(loopColor, Offset(size.width * it, cy - half), Offset(size.width * it, cy + half), stroke * 0.6f)
            }
        }
        val path = Path().apply {
            moveTo(0f, cy)
            var px = 0f
            while (px <= x) {
                lineTo(px, cy + amp * sin(px / wavelength * 2 * PI.toFloat() - phase.floatValue))
                px += 2f
            }
        }
        drawPath(path, color, style = Stroke(stroke, cap = StrokeCap.Round))
        drawLine(track, Offset(x + stroke * 1.5f, cy), Offset(size.width, cy), stroke, StrokeCap.Round)
        // Griff als senkrechter Balken.
        drawLine(color, Offset(x, cy - stroke * 2.4f), Offset(x, cy + stroke * 2.4f), stroke * 1.4f, StrokeCap.Round)
    }
}

/** Sanfter Verlauf aus der Coverfarbe als Hintergrund. */
fun coverGradient(top: Color, bottom: Color) = Brush.verticalGradient(listOf(top, bottom))

/**
 * Text (meist der Interpret) mit einem kleinen Wolken-Symbol davor, wenn der Titel vom eigenen Server kommt.
 * Mit [showSource] steht der Name des Servers (z. B. „Funkwhale“) klein dahinter.
 */
@Composable
fun TextWithSource(
    text: String,
    uri: Uri?,
    style: androidx.compose.ui.text.TextStyle,
    color: Color,
    modifier: Modifier = Modifier,
    showSource: Boolean = false,
) {
    val fromServer = strawberrytag.android.server.ServerAccess.isServerUri(uri)
    Row(modifier, verticalAlignment = Alignment.CenterVertically) {
        if (fromServer) {
            val name = strawberrytag.android.server.ServerAccess.sourceName()
            Icon(
                Icons.Rounded.Cloud, stringResource(R.string.from_server_name, name),
                Modifier.size(13.dp), tint = color.copy(alpha = 0.7f),
            )
            Spacer(Modifier.width(4.dp))
        }
        Text(text, Modifier.weight(1f, fill = false), maxLines = 1, overflow = TextOverflow.Ellipsis, style = style, color = color)
        if (fromServer && showSource) {
            Text(
                " · " + strawberrytag.android.server.ServerAccess.sourceName(), maxLines = 1,
                style = MaterialTheme.typography.labelSmall, color = color.copy(alpha = 0.7f),
            )
        }
    }
}
