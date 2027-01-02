package strawberrytag.android.ui

import android.widget.Toast
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.rounded.MoreVert
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Shuffle
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Card
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.SnackbarDuration
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.SnackbarResult
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.CustomAccessibilityAction
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import java.text.DateFormat
import java.util.Date
import kotlinx.coroutines.launch
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.data.Song
import strawberrytag.android.data.formatDuration
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.server.ServerLibrary
import strawberrytag.android.server.ServerPlaylist
import strawberrytag.android.server.ServerQueue
import strawberrytag.android.server.sync.PlaylistCopy
import strawberrytag.android.server.sync.ServerSync

private data class ServerRow(val key: Long, val song: Song)

/** Playlist auf dem Server zum Bearbeiten: am Griff verschieben, wischen entfernt mit „Rückgängig“. Gesendet wird kurz danach. */
@Composable
internal fun ServerPlaylistEditor(
    library: ServerLibrary, playlist: ServerPlaylist, songs: List<Song>, currentMediaId: String?, actions: LibraryActions, onBack: () -> Unit, bottomPadding: Dp,
) {
    val resources = LocalResources.current
    val scope = rememberCoroutineScope()
    val snackbar = remember { SnackbarHostState() }
    val listState = rememberLazyListState()
    var menu by remember { mutableStateOf(false) }
    var nextKey by remember(songs) { mutableLongStateOf(songs.size.toLong()) }
    var ordered by remember(songs) { mutableStateOf(songs.mapIndexed { i, s -> ServerRow(i.toLong(), s) }) }
    fun ids(rows: List<ServerRow>) = rows.mapNotNull { ServerAccess.trackId(it.song.uri) }
    fun commit(rows: List<ServerRow>) {
        ServerSync.editPlaylist(playlist.id, ids(ordered), ids(rows))
        ordered = rows
    }
    val reorder = rememberReorderState(listState) { from, to -> commit(ordered.moved(from, to)) }
    val rows = remember(ordered, reorder.from, reorder.to) { ordered.moved(reorder.from, reorder.to) }

    fun remove(key: Long): Boolean {
        val index = ordered.indexOfFirst { it.key == key }
        if (reorder.active || index < 0) return false
        val row = ordered[index]
        commit(ordered - row)
        snackbar.currentSnackbarData?.dismiss()
        scope.launch {
            val result = snackbar.showSnackbar(
                resources.getString(R.string.queue_removed_song, row.song.title), actionLabel = resources.getString(R.string.undo), duration = SnackbarDuration.Long,
            )
            if (result == SnackbarResult.ActionPerformed) commit(ordered.toMutableList().apply { add(index.coerceAtMost(size), row.copy(key = nextKey++)) })
        }
        return true
    }

    fun move(key: Long, by: Int): Boolean {
        val index = ordered.indexOfFirst { it.key == key }
        if (reorder.active || index < 0 || index + by !in ordered.indices) return false
        commit(ordered.moved(index, index + by))
        return true
    }

    Box(Modifier.fillMaxSize()) {
        Column(Modifier.fillMaxSize().statusBarsPadding()) {
            Row(Modifier.padding(horizontal = 4.dp, vertical = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                IconButton(onClick = onBack) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, stringResource(R.string.back)) }
                Column(Modifier.weight(1f)) {
                    Text(playlist.name.ifBlank { stringResource(R.string.unnamed) }, style = MaterialTheme.typography.titleLarge, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    Text(
                        pluralStringResource(R.plurals.songs_count, ordered.size, ordered.size) + " · " + formatDuration(ordered.sumOf { it.song.durationMs }),
                        style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 1,
                    )
                }
                val all = ordered.map { it.song }
                IconButton(onClick = { actions.play(all) }, enabled = all.isNotEmpty()) { Icon(Icons.Rounded.PlayArrow, stringResource(R.string.play)) }
                IconButton(onClick = { actions.play(all, shuffle = true) }, enabled = all.isNotEmpty()) { Icon(Icons.Rounded.Shuffle, stringResource(R.string.shuffle_play)) }
                Box {
                    IconButton(onClick = { menu = true }) { Icon(Icons.Rounded.MoreVert, stringResource(R.string.more)) }
                    ServerPlaylistMenu(library, playlist, menu, onDismiss = { menu = false }, onClose = onBack)
                }
            }
            if (ordered.isEmpty()) Text(
                stringResource(R.string.playlist_empty), Modifier.padding(24.dp), style = MaterialTheme.typography.bodyLarge, color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            LazyColumn(Modifier.weight(1f), state = listState, contentPadding = PaddingValues(bottom = bottomPadding + 16.dp)) {
                itemsIndexed(rows, key = { _, row -> row.key }) { i, row ->
                    val song = row.song
                    ReorderableSongRow(
                        song.title, song.artist, song.uri, song.uri,
                        current = song.id.toString() == currentMediaId,
                        background = MaterialTheme.colorScheme.background,
                        dragged = reorder.isDragged(row.key), canRemove = !reorder.active, showRemove = true,
                        onClick = { actions.play(ordered.map { it.song }, ordered.indexOfFirst { it.key == row.key }.coerceAtLeast(0)) },
                        onRemove = { remove(row.key) },
                        actions = buildList {
                            if (i > 0) add(CustomAccessibilityAction(resources.getString(R.string.move_up)) { move(row.key, -1) })
                            if (i < rows.lastIndex) add(CustomAccessibilityAction(resources.getString(R.string.move_down)) { move(row.key, 1) })
                            add(CustomAccessibilityAction(resources.getString(R.string.remove)) { remove(row.key) })
                        },
                        handle = Modifier.reorderHandle(reorder, row.key) { ordered.indexOfFirst { it.key == row.key } },
                        modifier = if (reorder.isDragged(row.key)) Modifier.reordered(reorder, row.key) else Modifier.animateItem(),
                    )
                }
            }
        }
        SnackbarHost(snackbar, Modifier.align(Alignment.BottomCenter).padding(bottom = bottomPadding))
    }
}

@Composable
private fun ServerPlaylistMenu(library: ServerLibrary, playlist: ServerPlaylist, expanded: Boolean, onDismiss: () -> Unit, onClose: () -> Unit) {
    val context = LocalContext.current
    val resources = LocalResources.current
    val scope = rememberCoroutineScope()
    var renaming by remember { mutableStateOf(false) }
    var deleting by remember { mutableStateOf(false) }

    /** Die Seite zeigt den alten Namen, deshalb schließt sie nach Erfolg. */
    fun run(block: suspend () -> Unit) {
        scope.launch {
            val error = library.changePlaylists(block)
            if (error == null) onClose() else Toast.makeText(context, error.resolve(resources), Toast.LENGTH_LONG).show()
        }
    }

    DropdownMenu(expanded, onDismiss) {
        DropdownMenuItem(text = { Text(stringResource(R.string.playlist_rename)) }, onClick = { onDismiss(); renaming = true })
        DropdownMenuItem(text = { Text(stringResource(R.string.playlist_delete)) }, onClick = { onDismiss(); deleting = true })
    }
    if (renaming) NameDialog(
        stringResource(R.string.playlist_rename_title), playlist.name, stringResource(R.string.playlist_rename),
        { renaming = false; run { ServerSync.renamePlaylist(playlist, it.trim()) } },
    ) { renaming = false }
    if (deleting) AlertDialog(
        onDismissRequest = { deleting = false },
        title = { Text(stringResource(R.string.playlist_delete_title, playlist.name)) },
        text = { Text(stringResource(R.string.server_playlist_delete_text, ServerAccess.sourceName())) },
        confirmButton = { TextButton(onClick = { deleting = false; run { ServerSync.deletePlaylist(playlist) } }) { Text(stringResource(R.string.playlist_delete)) } },
        dismissButton = { TextButton(onClick = { deleting = false }) { Text(stringResource(R.string.cancel)) } },
    )
}

/** Auf dem Server gelöschte Playlist, die sich noch wiederherstellen lässt. */
@Composable
internal fun DeletedPlaylistRow(library: ServerLibrary, copy: PlaylistCopy) {
    val context = LocalContext.current
    val resources = LocalResources.current
    val scope = rememberCoroutineScope()
    var busy by remember { mutableStateOf(false) }
    Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(copy.name.ifBlank { stringResource(R.string.unnamed) }, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Text(
                stringResource(R.string.server_playlist_deleted, DateFormat.getDateInstance(DateFormat.MEDIUM).format(Date(copy.deletedMs))),
                style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        TextButton(
            enabled = !busy,
            onClick = {
                busy = true
                scope.launch {
                    val error: UiText? = library.changePlaylists { ServerSync.restorePlaylist(copy) }
                    busy = false
                    if (error != null) Toast.makeText(context, error.resolve(resources), Toast.LENGTH_LONG).show()
                }
            },
        ) { Text(stringResource(R.string.server_playlist_restore)) }
    }
}

/** „Dort weiterhören“: Warteschlange eines anderen Geräts mit Titel, Stelle und Zeit. */
@Composable
internal fun QueueOfferCard(queue: ServerQueue, onContinue: (ServerQueue) -> Unit) = Card(Modifier.fillMaxWidth().padding(8.dp)) {
    Column(Modifier.padding(16.dp)) {
        val track = queue.tracks[queue.index]
        Text(stringResource(R.string.server_queue_offer), style = MaterialTheme.typography.titleMedium)
        Text(listOf(track.title, track.artist).filter { it.isNotBlank() }.joinToString(" · "), maxLines = 2, overflow = TextOverflow.Ellipsis)
        Text(
            listOfNotNull(
                formatDuration(queue.positionMs),
                queue.changedMs.takeIf { it > 0 }?.let { DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT).format(Date(it)) },
                queue.changedBy.takeIf { it.isNotBlank() },
            ).joinToString(" · "),
            style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.End) {
            TextButton(onClick = { ServerSync.queueAnswered(queue) }) { Text(stringResource(R.string.server_queue_dismiss)) }
            TextButton(onClick = { ServerSync.queueAnswered(queue); onContinue(queue) }) { Text(stringResource(R.string.server_queue_continue)) }
        }
    }
}
