package strawberrytag.android.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.SnackbarDuration
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.SnackbarResult
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.CustomAccessibilityAction
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch
import strawberrytag.android.R
import strawberrytag.android.playback.PlayerConnection
import strawberrytag.android.playback.QueueEntry
import strawberrytag.android.playback.QueueRows
import strawberrytag.android.playback.RemovedEntries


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
    val reorder = rememberReorderState(listState) { from, to ->
        committed = committed.move(from, to)
        player.move(from, to)
    }
    LaunchedEffect(queue, currentIndex) {
        val updated = committed.update(queue)
        // Von anderer Stelle geändert: Die gemerkten Stellen gelten nicht mehr.
        if (!updated.sameOrder(committed)) reorder.cancel()
        committed = updated
        currentKey = updated.rows.getOrNull(currentIndex)?.key
    }
    val rows = remember(committed, reorder.from, reorder.to) { committed.move(reorder.from, reorder.to).rows }

    fun showRemoved(message: String, removed: RemovedEntries) {
        snackbar.currentSnackbarData?.dismiss()
        scope.launch {
            val result = snackbar.showSnackbar(message, actionLabel = resources.getString(R.string.undo), duration = SnackbarDuration.Long)
            if (result == SnackbarResult.ActionPerformed) player.restore(removed)
        }
    }

    fun remove(key: Long): Boolean {
        val index = committed.indexOf(key)
        if (reorder.active || index < 0) return false
        val title = committed.rows[index].entry.title
        val removed = player.removeAt(index) ?: return false
        committed = committed.remove(index)
        showRemoved(resources.getString(R.string.queue_removed_song, title), removed)
        return true
    }

    fun move(key: Long, by: Int): Boolean {
        val index = committed.indexOf(key)
        if (reorder.active || index < 0 || index + by !in committed.rows.indices) return false
        committed = committed.move(index, index + by)
        player.move(index, index + by)
        return true
    }

    Box(Modifier.fillMaxWidth().height(560.dp)) {
        Column(Modifier.fillMaxSize()) {
            Row(Modifier.padding(start = 20.dp, end = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                Text(stringResource(R.string.queue_title, queue.size), Modifier.weight(1f), style = MaterialTheme.typography.titleLarge)
                TextButton(
                    onClick = {
                        val removed = if (!reorder.active) player.clearOthers() else null
                        if (removed != null) showRemoved(resources.getQuantityString(R.plurals.queue_removed_songs, removed.items.size, removed.items.size), removed) else if (queue.size == 1) confirmStop = true
                    },
                ) { Text(stringResource(R.string.queue_clear)) }
            }
            LazyColumn(Modifier.weight(1f), state = listState) {
                itemsIndexed(rows, key = { _, row -> row.key }) { i, row ->
                    val current = row.key == currentKey
                    ReorderableSongRow(
                        row.entry.title, row.entry.artist, row.entry.uri, artworkUriFor(row.entry.mediaId) ?: row.entry.uri, current,
                        background = MaterialTheme.colorScheme.surfaceContainer,
                        dragged = reorder.isDragged(row.key), canRemove = !current && !reorder.active,
                        showRemove = !current,
                        onClick = { committed.indexOf(row.key).takeIf { it >= 0 }?.let(player::skipTo) },
                        onRemove = { remove(row.key) },
                        actions = buildList {
                            if (i > 0) add(CustomAccessibilityAction(stringResource(R.string.move_up)) { move(row.key, -1) })
                            if (i < rows.lastIndex) add(CustomAccessibilityAction(stringResource(R.string.move_down)) { move(row.key, 1) })
                            if (!current) add(CustomAccessibilityAction(stringResource(R.string.remove)) { remove(row.key) })
                        },
                        handle = Modifier.reorderHandle(reorder, row.key) { committed.indexOf(row.key) },
                        modifier = if (reorder.isDragged(row.key)) Modifier.reordered(reorder, row.key) else Modifier.animateItem(),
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
