package strawberrytag.android.ui

import android.net.Uri
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.scrollBy
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyListItemInfo
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.DragHandle
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.SwipeToDismissBox
import androidx.compose.material3.SwipeToDismissBoxValue
import androidx.compose.material3.Text
import androidx.compose.material3.rememberSwipeToDismissBoxState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.CustomAccessibilityAction
import androidx.compose.ui.semantics.customActions
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.zIndex
import kotlinx.coroutines.launch
import strawberrytag.android.R
import strawberrytag.android.playback.QueueSlot
import strawberrytag.android.playback.dropIndex
import strawberrytag.android.playback.edgeScroll

private fun LazyListItemInfo.toSlot() = QueueSlot(index, offset, size)

/** Verschieben von Zeilen am Griff. Die Liste darf nur die Zeilen enthalten, ihre Stellen sind die der Einträge. */
class ReorderState(private val list: LazyListState, private val onMove: (from: Int, to: Int) -> Unit) {
    /** Gezogene Zeile: von welcher Stelle und wohin sie beim Loslassen kommt. */
    private data class Drag(val key: Long, val from: Int, val to: Int)

    private var drag by mutableStateOf<Drag?>(null)
    private var top by mutableFloatStateOf(0f)

    val active: Boolean get() = drag != null
    val from: Int get() = drag?.from ?: 0
    val to: Int get() = drag?.to ?: 0
    internal val key: Long? get() = drag?.key

    fun isDragged(key: Long) = drag?.key == key

    fun cancel() { drag = null }

    internal fun start(key: Long, index: Int) {
        val item = itemOf(key)
        if (drag != null || index < 0 || item == null) return
        top = item.offset.toFloat()
        drag = Drag(key, index, index)
    }

    internal fun moveBy(key: Long, amount: Float) {
        if (!isDragged(key)) return
        top += amount
        settle()
    }

    internal fun drop(key: Long) {
        val d = drag?.takeIf { it.key == key } ?: return
        drag = null
        if (d.from != d.to) onMove(d.from, d.to)
    }

    internal fun translation(key: Long): Float = itemOf(key)?.let { top - it.offset } ?: 0f

    private fun itemOf(key: Long) = list.layoutInfo.visibleItemsInfo.firstOrNull { it.key == key }

    /** Neue Stelle der gezogenen Zeile bestimmen, sobald die Liste die letzte Änderung angeordnet hat. */
    private fun settle() {
        val d = drag ?: return
        val visible = list.layoutInfo.visibleItemsInfo
        val item = visible.firstOrNull { it.key == d.key && it.index == d.to } ?: return
        val target = dropIndex(visible.map { it.toSlot() }, item.toSlot(), top)
        if (target == d.to) return
        // Sonst folgt die Liste der ersten sichtbaren Zeile, wenn gerade diese verschoben wird.
        list.requestScrollToItem(list.firstVisibleItemIndex, list.firstVisibleItemScrollOffset)
        drag = d.copy(to = target)
    }

    /** Am oberen und unteren Rand weiterrollen, solange gezogen wird. */
    internal suspend fun autoScroll() {
        var last = withFrameNanos { it }
        while (drag != null) {
            val now = withFrameNanos { it }
            val d = drag ?: break
            val layout = list.layoutInfo
            val size = itemOf(d.key)?.size ?: 0
            val speed = edgeScroll(top, size, layout.viewportStartOffset, layout.viewportEndOffset)
            if (speed != 0f) {
                list.scrollBy(speed * size * (now - last) / 1_000_000_000f)
                settle()
            }
            last = now
        }
    }
}

@Composable
fun rememberReorderState(list: LazyListState, onMove: (from: Int, to: Int) -> Unit): ReorderState {
    val move by rememberUpdatedState(onMove)
    val state = remember(list) { ReorderState(list) { from, to -> move(from, to) } }
    LaunchedEffect(state.key) { state.autoScroll() }
    return state
}

/** Der Griff verbraucht die Bewegung; Liste, Wischen und Blatt bekommen davon nichts. */
@Composable
fun Modifier.reorderHandle(state: ReorderState, key: Long, index: () -> Int): Modifier {
    val current by rememberUpdatedState(index)
    return pointerInput(state, key) {
        detectDragGestures(
            onDragStart = { state.start(key, current()) },
            onDragEnd = { state.drop(key) },
            onDragCancel = { if (state.isDragged(key)) state.cancel() },
        ) { change, amount ->
            change.consume()
            state.moveBy(key, amount.y)
        }
    }
}

/** Die gezogene Zeile folgt dem Finger. */
fun Modifier.reordered(state: ReorderState, key: Long): Modifier = zIndex(1f).graphicsLayer { translationY = state.translation(key) }

/** Zeile mit Cover, Griff zum Verschieben und Entfernen per Knopf oder Wischen. */
@Composable
fun ReorderableSongRow(
    title: String,
    artist: String,
    uri: Uri?,
    artwork: Uri?,
    current: Boolean,
    background: Color,
    dragged: Boolean,
    canRemove: Boolean,
    showRemove: Boolean,
    onClick: () -> Unit,
    onRemove: () -> Boolean,
    actions: List<CustomAccessibilityAction>,
    handle: Modifier,
    modifier: Modifier,
    /** Der Titel fehlt auf dem Gerät. */
    missing: Boolean = false,
) {
    val colors = MaterialTheme.colorScheme
    val scope = rememberCoroutineScope()
    val swipe = rememberSwipeToDismissBoxState()
    val nowPlaying = stringResource(R.string.now_playing)
    SwipeToDismissBox(
        swipe,
        backgroundContent = {
            val toEnd = swipe.dismissDirection == SwipeToDismissBoxValue.StartToEnd
            Box(
                Modifier.fillMaxSize().background(if (swipe.dismissDirection == SwipeToDismissBoxValue.Settled) Color.Transparent else colors.errorContainer).padding(horizontal = 24.dp),
                contentAlignment = if (toEnd) Alignment.CenterStart else Alignment.CenterEnd,
            ) { if (swipe.dismissDirection != SwipeToDismissBoxValue.Settled) Icon(Icons.Rounded.Delete, null, tint = colors.onErrorContainer) }
        },
        modifier = modifier,
        gesturesEnabled = canRemove,
        // Inzwischen läuft der Titel: Die Zeile kommt zurück.
        onDismiss = { if (!onRemove()) scope.launch { swipe.reset() } },
    ) {
        Row(
            Modifier.fillMaxWidth()
                .background(if (dragged) colors.surfaceContainerHighest else background)
                .clickable(enabled = !missing, onClick = onClick)
                .semantics {
                    customActions = actions
                    if (current) stateDescription = nowPlaying
                }
                .padding(start = 16.dp, end = 4.dp, top = 6.dp, bottom = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            ArtworkImage(artwork, Modifier.size(44.dp), RoundedCornerShape(8.dp), sizePx = 128, gray = missing)
            Spacer(Modifier.width(12.dp))
            Column(Modifier.weight(1f)) {
                Text(title, maxLines = 1, overflow = TextOverflow.Ellipsis, fontWeight = if (current) FontWeight.Bold else FontWeight.Normal, color = if (current) colors.primary else if (missing) colors.onSurfaceVariant else Color.Unspecified)
                TextWithSource(artist, uri, style = MaterialTheme.typography.bodySmall, color = colors.onSurfaceVariant)
            }
            if (showRemove) IconButton(onClick = { onRemove() }) { Icon(Icons.Rounded.Close, stringResource(R.string.remove)) }
            Box(handle.size(48.dp).clip(RoundedCornerShape(14.dp)), contentAlignment = Alignment.Center) {
                Icon(Icons.Rounded.DragHandle, null, tint = colors.onSurfaceVariant)
            }
        }
    }
}
