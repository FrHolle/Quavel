package strawberrytag.android.ui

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
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListItemInfo
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.DragHandle
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.SnackbarDuration
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.SnackbarResult
import androidx.compose.material3.SwipeToDismissBox
import androidx.compose.material3.SwipeToDismissBoxValue
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberSwipeToDismissBoxState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalResources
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
import strawberrytag.android.playback.PlayerConnection
import strawberrytag.android.playback.QueueEntry
import strawberrytag.android.playback.QueueRows
import strawberrytag.android.playback.QueueSlot
import strawberrytag.android.playback.RemovedEntries
import strawberrytag.android.playback.dropIndex
import strawberrytag.android.playback.edgeScroll

/** Gezogene Zeile: von welcher Stelle und wohin sie beim Loslassen kommt. */
private data class QueueDrag(val key: Long, val from: Int, val to: Int)

private fun LazyListItemInfo.toSlot() = QueueSlot(index, offset, size)

/**
 * Warteschlange: Antippen springt, am Griff ziehen verschiebt, seitlich wischen entfernt mit „Rückgängig“.
 * Der laufende Titel lässt sich verschieben, aber nicht entfernen. Für Screenreader gibt es alles auch als Aktionen.
 */
@Composable
fun QueueList(queue: List<QueueEntry>, currentIndex: Int, player: PlayerConnection) {
    val listState = rememberLazyListState(initialFirstVisibleItemIndex = (currentIndex - 2).coerceAtLeast(0))
    val scope = rememberCoroutineScope()
    val snackbar = remember { SnackbarHostState() }
    val resources = LocalResources.current
    var confirmStop by remember { mutableStateOf(false) }

    // Reihenfolge wie im Player; während des Ziehens zeigt die Liste schon die neue, verschoben wird erst beim Loslassen.
    var committed by remember { mutableStateOf(QueueRows(queue)) }
    var currentKey by remember { mutableStateOf(committed.rows.getOrNull(currentIndex)?.key) }
    var drag by remember { mutableStateOf<QueueDrag?>(null) }
    var dragTop by remember { mutableFloatStateOf(0f) }
    LaunchedEffect(queue, currentIndex) {
        val updated = committed.update(queue)
        // Von anderer Stelle geändert: Die gemerkten Stellen gelten nicht mehr.
        if (!updated.sameOrder(committed)) drag = null
        committed = updated
        currentKey = updated.rows.getOrNull(currentIndex)?.key
    }
    val from = drag?.from ?: 0
    val to = drag?.to ?: 0
    val rows = remember(committed, from, to) { committed.move(from, to).rows }

    fun showRemoved(message: String, removed: RemovedEntries) {
        snackbar.currentSnackbarData?.dismiss()
        scope.launch {
            val result = snackbar.showSnackbar(message, actionLabel = resources.getString(R.string.undo), duration = SnackbarDuration.Long)
            if (result == SnackbarResult.ActionPerformed) player.restore(removed)
        }
    }

    fun remove(key: Long): Boolean {
        val index = committed.indexOf(key)
        if (drag != null || index < 0) return false
        val title = committed.rows[index].entry.title
        val removed = player.removeAt(index) ?: return false
        committed = committed.remove(index)
        showRemoved(resources.getString(R.string.queue_removed_song, title), removed)
        return true
    }

    fun move(key: Long, by: Int): Boolean {
        val index = committed.indexOf(key)
        if (drag != null || index < 0 || index + by !in committed.rows.indices) return false
        committed = committed.move(index, index + by)
        player.move(index, index + by)
        return true
    }

    /** Neue Stelle der gezogenen Zeile bestimmen, sobald die Liste die letzte Änderung angeordnet hat. */
    fun settle() {
        val d = drag ?: return
        val visible = listState.layoutInfo.visibleItemsInfo
        val item = visible.firstOrNull { it.key == d.key && it.index == d.to } ?: return
        val target = dropIndex(visible.map { it.toSlot() }, item.toSlot(), dragTop)
        if (target == d.to) return
        // Sonst folgt die Liste der ersten sichtbaren Zeile, wenn gerade diese verschoben wird.
        listState.requestScrollToItem(listState.firstVisibleItemIndex, listState.firstVisibleItemScrollOffset)
        drag = d.copy(to = target)
    }

    fun drop() {
        val d = drag ?: return
        drag = null
        if (d.from == d.to) return
        committed = committed.move(d.from, d.to)
        player.move(d.from, d.to)
    }

    // Am oberen und unteren Rand weiterrollen, solange gezogen wird.
    LaunchedEffect(drag?.key) {
        var last = withFrameNanos { it }
        while (drag != null) {
            val now = withFrameNanos { it }
            val d = drag ?: break
            val layout = listState.layoutInfo
            val size = layout.visibleItemsInfo.firstOrNull { it.key == d.key }?.size ?: 0
            val speed = edgeScroll(dragTop, size, layout.viewportStartOffset, layout.viewportEndOffset)
            if (speed != 0f) {
                listState.scrollBy(speed * size * (now - last) / 1_000_000_000f)
                settle()
            }
            last = now
        }
    }

    Box(Modifier.fillMaxWidth().height(560.dp)) {
        Column(Modifier.fillMaxSize()) {
            Row(Modifier.padding(start = 20.dp, end = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                Text(stringResource(R.string.queue_title, queue.size), Modifier.weight(1f), style = MaterialTheme.typography.titleLarge)
                TextButton(
                    onClick = {
                        val removed = if (drag == null) player.clearOthers() else null
                        if (removed != null) showRemoved(resources.getQuantityString(R.plurals.queue_removed_songs, removed.items.size, removed.items.size), removed) else if (queue.size == 1) confirmStop = true
                    },
                ) { Text(stringResource(R.string.queue_clear)) }
            }
            LazyColumn(Modifier.weight(1f), state = listState) {
                itemsIndexed(rows, key = { _, row -> row.key }) { i, row ->
                    val dragged = drag?.key == row.key
                    val current = row.key == currentKey
                    QueueRowItem(
                        row.entry, current, dragged, swipeEnabled = !current && drag == null,
                        onClick = { committed.indexOf(row.key).takeIf { it >= 0 }?.let(player::skipTo) },
                        onRemove = { remove(row.key) },
                        actions = buildList {
                            if (i > 0) add(CustomAccessibilityAction(stringResource(R.string.move_up)) { move(row.key, -1) })
                            if (i < rows.lastIndex) add(CustomAccessibilityAction(stringResource(R.string.move_down)) { move(row.key, 1) })
                            if (!current) add(CustomAccessibilityAction(stringResource(R.string.remove)) { remove(row.key) })
                        },
                        handle = Modifier.pointerInput(row.key) {
                            // Der Griff verbraucht die Bewegung; Liste, Wischen und Blatt bekommen davon nichts.
                            detectDragGestures(
                                onDragStart = {
                                    val index = committed.indexOf(row.key)
                                    val item = listState.layoutInfo.visibleItemsInfo.firstOrNull { it.key == row.key }
                                    if (drag == null && index >= 0 && item != null) {
                                        dragTop = item.offset.toFloat()
                                        drag = QueueDrag(row.key, index, index)
                                    }
                                },
                                onDragEnd = { if (drag?.key == row.key) drop() },
                                onDragCancel = { if (drag?.key == row.key) drag = null },
                            ) { change, amount ->
                                change.consume()
                                if (drag?.key == row.key) {
                                    dragTop += amount.y
                                    settle()
                                }
                            }
                        },
                        modifier = if (dragged) {
                            Modifier.zIndex(1f).graphicsLayer {
                                val item = listState.layoutInfo.visibleItemsInfo.firstOrNull { it.key == row.key }
                                translationY = if (item != null) dragTop - item.offset else 0f
                            }
                        } else Modifier.animateItem(),
                    )
                }
            }
        }
        SnackbarHost(snackbar, Modifier.align(Alignment.BottomCenter))
    }

    if (confirmStop) {
        AlertDialog(
            onDismissRequest = { confirmStop = false },
            title = { Text(stringResource(R.string.queue_stop_title)) },
            text = { Text(stringResource(R.string.queue_stop_text)) },
            confirmButton = { TextButton(onClick = { confirmStop = false; player.clear() }) { Text(stringResource(R.string.queue_stop)) } },
            dismissButton = { TextButton(onClick = { confirmStop = false }) { Text(stringResource(R.string.cancel)) } },
        )
    }
}

@Composable
private fun QueueRowItem(
    entry: QueueEntry,
    current: Boolean,
    dragged: Boolean,
    swipeEnabled: Boolean,
    onClick: () -> Unit,
    onRemove: () -> Boolean,
    actions: List<CustomAccessibilityAction>,
    handle: Modifier,
    modifier: Modifier,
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
        gesturesEnabled = swipeEnabled,
        // Inzwischen läuft der Titel: Die Zeile kommt zurück.
        onDismiss = { if (!onRemove()) scope.launch { swipe.reset() } },
    ) {
        Row(
            Modifier.fillMaxWidth()
                .background(if (dragged) colors.surfaceContainerHighest else colors.surfaceContainer)
                .clickable(onClick = onClick)
                .semantics {
                    customActions = actions
                    if (current) stateDescription = nowPlaying
                }
                .padding(start = 16.dp, end = 4.dp, top = 6.dp, bottom = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            ArtworkImage(artworkUriFor(entry.mediaId) ?: entry.uri, Modifier.size(44.dp), RoundedCornerShape(8.dp), sizePx = 128)
            Spacer(Modifier.width(12.dp))
            Column(Modifier.weight(1f)) {
                Text(entry.title, maxLines = 1, overflow = TextOverflow.Ellipsis, fontWeight = if (current) FontWeight.Bold else FontWeight.Normal, color = if (current) colors.primary else Color.Unspecified)
                TextWithSource(entry.artist, entry.uri, style = MaterialTheme.typography.bodySmall, color = colors.onSurfaceVariant)
            }
            if (!current) IconButton(onClick = { onRemove() }) { Icon(Icons.Rounded.Close, stringResource(R.string.remove)) }
            Box(handle.size(48.dp).clip(RoundedCornerShape(14.dp)), contentAlignment = Alignment.Center) {
                Icon(Icons.Rounded.DragHandle, null, tint = colors.onSurfaceVariant)
            }
        }
    }
}
