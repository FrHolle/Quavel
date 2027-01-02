package strawberrytag.android.ui

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.clickable
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.automirrored.rounded.QueueMusic
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Favorite
import androidx.compose.material.icons.rounded.FileDownload
import androidx.compose.material.icons.rounded.MoreVert
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Shuffle
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Icon
import androidx.compose.material3.ListItem
import androidx.compose.material3.ListItemDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.SnackbarDuration
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.SnackbarResult
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.CustomAccessibilityAction
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.data.LocalPlaylist
import strawberrytag.android.data.PlaylistEntry
import strawberrytag.android.data.PlaylistMatcher
import strawberrytag.android.data.PlaylistStore
import strawberrytag.android.data.Song
import strawberrytag.android.data.formatDuration
import strawberrytag.android.sync.AppSync
import strawberrytag.android.uiText

@Composable
fun LocalPlaylist.title(): String = if (isFavorites) stringResource(R.string.server_favorites) else name.ifBlank { stringResource(R.string.unnamed) }

/** Reiter „Playlists“: Favoriten zuerst, dann die eigenen in der Reihenfolge, in der sie angelegt wurden. */
@OptIn(ExperimentalFoundationApi::class)
@Composable
fun PlaylistsTab(
    lists: List<LocalPlaylist>,
    songs: List<Song>,
    matcher: PlaylistMatcher,
    query: String,
    padding: PaddingValues,
    actions: LibraryActions,
    onOpen: (LocalPlaylist) -> Unit,
) {
    val context = LocalContext.current
    val store = remember { PlaylistStore.get(context) }
    var creating by rememberSaveable { mutableStateOf(false) }
    val importer = rememberPlaylistImport(store, songs)
    val named = lists.map { it to it.title() }
    val shown = named.filter { query.isEmpty() || it.second.contains(query, true) }
    LazyColumn(contentPadding = padding) {
        if (query.isEmpty()) item {
            FlowRow(Modifier.padding(horizontal = 8.dp, vertical = 4.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Button(onClick = { creating = true }) {
                    Icon(Icons.Rounded.Add, null, Modifier.size(18.dp)); Spacer(Modifier.width(6.dp)); Text(stringResource(R.string.playlist_new), maxLines = 1)
                }
                FilledTonalButton(onClick = importer) {
                    Icon(Icons.Rounded.FileDownload, null, Modifier.size(18.dp)); Spacer(Modifier.width(6.dp)); Text(stringResource(R.string.playlist_import), maxLines = 1)
                }
            }
        }
        if (query.isNotEmpty() && shown.isEmpty()) item { NothingFound(query) }
        items(shown, key = { it.first.id }) { (list, title) ->
            var menu by remember { mutableStateOf(false) }
            Box {
                Row(
                    Modifier.fillMaxWidth()
                        .combinedClickable(onClick = { onOpen(list) }, onLongClickLabel = stringResource(R.string.open_menu), onLongClick = { menu = true })
                        .padding(horizontal = 12.dp, vertical = 10.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Surface(shape = RoundedCornerShape(14.dp), color = MaterialTheme.colorScheme.secondaryContainer, modifier = Modifier.size(48.dp)) {
                        Box(contentAlignment = Alignment.Center) { Icon(if (list.isFavorites) Icons.Rounded.Favorite else Icons.AutoMirrored.Rounded.QueueMusic, null) }
                    }
                    Spacer(Modifier.width(14.dp))
                    Column(Modifier.weight(1f)) {
                        Text(title, maxLines = 1, overflow = TextOverflow.Ellipsis, fontWeight = FontWeight.Medium)
                        Text(
                            pluralStringResource(R.plurals.songs_count, list.entries.size, list.entries.size),
                            style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                }
                PlaylistMenu(list, matcher, menu, actions, onDismiss = { menu = false })
            }
        }
    }
    if (creating) NameDialog(stringResource(R.string.playlist_new), "", stringResource(R.string.playlist_create), { creating = false; store.create(it, emptyList()) }) { creating = false }
}

/** Menü einer Playlist samt seinen Dialogen. */
@Composable
private fun PlaylistMenu(list: LocalPlaylist, matcher: PlaylistMatcher, expanded: Boolean, actions: LibraryActions, onDismiss: () -> Unit) {
    val context = LocalContext.current
    val resources = LocalResources.current
    val store = remember { PlaylistStore.get(context) }
    val scope = rememberCoroutineScope()
    var renaming by rememberSaveable { mutableStateOf(false) }
    var deleting by rememberSaveable { mutableStateOf(false) }
    val title = list.title()
    val songs = { list.entries.mapNotNull(matcher::find) }
    // Kein Typ für M3U: Android hängt sonst je nach Gerät eine zweite Endung an.
    val exporter = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/octet-stream")) { uri ->
        if (uri != null) scope.launch {
            val message = runCatching { store.export(songs(), uri) }
                .fold({ UiText.Res(R.string.playlist_exported) }, { UiText.Res(R.string.playlist_export_failed, it.uiText()) })
            Toast.makeText(context, message.resolve(resources), Toast.LENGTH_LONG).show()
        }
    }

    @Composable
    fun entry(text: Int, enabled: Boolean = true, onClick: () -> Unit) =
        DropdownMenuItem(text = { Text(stringResource(text)) }, enabled = enabled, onClick = { onDismiss(); onClick() })

    DropdownMenu(expanded, onDismiss) {
        val filled = list.entries.isNotEmpty()
        entry(R.string.play, filled) { songs().takeIf { it.isNotEmpty() }?.let { actions.play(it) } }
        entry(R.string.play_next, filled) { songs().takeIf { it.isNotEmpty() }?.let(actions::playNext) }
        entry(R.string.enqueue, filled) { songs().takeIf { it.isNotEmpty() }?.let(actions::enqueue) }
        entry(R.string.playlist_export, filled) { exporter.launch(title.replace(Regex("[\\\\/:*?\"<>|\\p{Cntrl}]"), "_") + ".m3u8") }
        if (!list.isFavorites) {
            entry(R.string.playlist_rename) { renaming = true }
            entry(R.string.playlist_delete) { deleting = true }
        }
    }
    if (renaming) NameDialog(stringResource(R.string.playlist_rename_title), list.name, stringResource(R.string.playlist_rename), { renaming = false; store.rename(list.id, it) }) { renaming = false }
    val synced by AppSync.playlistSync.collectAsState()
    if (deleting && list.id in synced.synced) AlertDialog(
        onDismissRequest = { deleting = false },
        title = { Text(stringResource(R.string.playlist_delete_title, title)) },
        text = { Text(stringResource(R.string.playlist_delete_synced_text)) },
        // Untereinander, sonst brechen die Beschriftungen auf schmalen Anzeigen um.
        confirmButton = {
            Column(horizontalAlignment = Alignment.End) {
                TextButton(onClick = { deleting = false; AppSync.deletePlaylist(list.id, everywhere = false) }) { Text(stringResource(R.string.playlist_delete_here)) }
                TextButton(onClick = { deleting = false; AppSync.deletePlaylist(list.id, everywhere = true) }) { Text(stringResource(R.string.playlist_delete_everywhere)) }
                TextButton(onClick = { deleting = false }) { Text(stringResource(R.string.cancel)) }
            }
        },
    )
    else if (deleting) AlertDialog(
        onDismissRequest = { deleting = false },
        title = { Text(stringResource(R.string.playlist_delete_title, title)) },
        text = { Text(stringResource(R.string.playlist_delete_text)) },
        confirmButton = { TextButton(onClick = { deleting = false; store.delete(list.id) }) { Text(stringResource(R.string.playlist_delete)) } },
        dismissButton = { TextButton(onClick = { deleting = false }) { Text(stringResource(R.string.cancel)) } },
    )
}

@Composable
private fun rememberPlaylistImport(store: PlaylistStore, songs: List<Song>): () -> Unit {
    val context = LocalContext.current
    val resources = LocalResources.current
    val scope = rememberCoroutineScope()
    val library by rememberUpdatedState(songs)
    // Alle Dateien: Viele Speicher kennen den Typ von M3U-Dateien nicht.
    val launcher = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) scope.launch {
            val message = runCatching { store.import(uri, displayName(context, uri), library) }
                .fold({ UiText.Res(R.string.playlist_imported, it.name, it.found, it.total) }, { UiText.Res(R.string.playlist_import_failed, it.uiText()) })
            Toast.makeText(context, message.resolve(resources), Toast.LENGTH_LONG).show()
        }
    }
    return { launcher.launch(arrayOf("*/*")) }
}

/** Dateiname ohne Endung. */
private suspend fun displayName(context: Context, uri: Uri): String = withContext(Dispatchers.IO) {
    val name = runCatching {
        context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { if (it.moveToFirst()) it.getString(0) else null }
    }.getOrNull()
    name?.replace(Regex("\\.m3u8?$", RegexOption.IGNORE_CASE), "")?.ifBlank { null } ?: "M3U"
}

@Composable
internal fun NameDialog(title: String, initial: String, confirm: String, onConfirm: (String) -> Unit, onDismiss: () -> Unit) {
    var name by rememberSaveable { mutableStateOf(initial) }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(title) },
        text = { OutlinedTextField(name, { name = it }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.playlist_name)) }, singleLine = true) },
        confirmButton = { TextButton(onClick = { onConfirm(name) }, enabled = name.isNotBlank()) { Text(confirm) } },
        dismissButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.cancel)) } },
    )
}

/** Playlist wählen oder eine neue anlegen; [lists] mit Name und Anzahl, null, solange sie laden. */
@Composable
fun PlaylistPicker(lists: List<Pair<String, Int>>?, empty: String, onPick: (index: Int?, newName: String) -> Unit, onDismiss: () -> Unit) {
    var newName by remember { mutableStateOf("") }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.add_to_playlist)) },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState())) {
                when {
                    lists == null -> LoadingIndicator()
                    lists.isEmpty() -> Text(empty, style = MaterialTheme.typography.bodyMedium)
                    else -> lists.forEachIndexed { i, (name, count) ->
                        ListItem(
                            headlineContent = { Text(name, maxLines = 1, overflow = TextOverflow.Ellipsis) },
                            supportingContent = { Text(pluralStringResource(R.plurals.songs_count, count, count)) },
                            modifier = Modifier.clickable { onPick(i, "") },
                            colors = ListItemDefaults.colors(containerColor = Color.Transparent),
                        )
                    }
                }
                Spacer(Modifier.height(8.dp))
                OutlinedTextField(newName, { newName = it }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.playlist_new)) }, singleLine = true)
            }
        },
        confirmButton = { TextButton(onClick = { onPick(null, newName) }, enabled = newName.isNotBlank()) { Text(stringResource(R.string.playlist_create)) } },
        dismissButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.cancel)) } },
    )
}

private data class PlaylistRow(val key: Long, val entry: PlaylistEntry)

/** Eine Playlist: am Griff verschieben, wischen entfernt mit „Rückgängig“. Fehlende Titel bleiben ausgegraut stehen. */
@Composable
fun PlaylistScreen(list: LocalPlaylist, matcher: PlaylistMatcher, currentMediaId: String?, actions: LibraryActions, onBack: () -> Unit, bottomPadding: Dp) {
    val context = LocalContext.current
    val resources = LocalResources.current
    val store = remember { PlaylistStore.get(context) }
    val scope = rememberCoroutineScope()
    val snackbar = remember { SnackbarHostState() }
    val listState = rememberLazyListState()
    var menu by remember { mutableStateOf(false) }

    // Ein Titel darf mehrfach vorkommen, deshalb eigene Schlüssel.
    var nextKey by remember { mutableLongStateOf(list.entries.size.toLong()) }
    var ordered by remember { mutableStateOf(list.entries.mapIndexed { i, e -> PlaylistRow(i.toLong(), e) }) }
    fun commit(rows: List<PlaylistRow>) {
        ordered = rows
        store.setEntries(list.id, rows.map { it.entry })
    }
    val reorder = rememberReorderState(listState) { from, to -> commit(ordered.moved(from, to)) }
    LaunchedEffect(list.entries) {
        if (ordered.map { it.entry } == list.entries) return@LaunchedEffect
        // Von anderer Stelle geändert, etwa über das Herz im Player.
        reorder.cancel()
        ordered = list.entries.mapIndexed { i, e -> PlaylistRow(nextKey + i, e) }
        nextKey += list.entries.size
    }
    val rows = remember(ordered, reorder.from, reorder.to) { ordered.moved(reorder.from, reorder.to) }
    val found = remember(ordered, matcher) { ordered.associate { it.key to matcher.find(it.entry) } }
    val songs = remember(ordered, found) { ordered.mapNotNull { found[it.key] } }

    fun remove(key: Long): Boolean {
        val index = ordered.indexOfFirst { it.key == key }
        if (reorder.active || index < 0) return false
        val row = ordered[index]
        commit(ordered - row)
        snackbar.currentSnackbarData?.dismiss()
        scope.launch {
            val result = snackbar.showSnackbar(
                resources.getString(R.string.queue_removed_song, row.entry.title), actionLabel = resources.getString(R.string.undo), duration = SnackbarDuration.Long,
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
                    Text(list.title(), style = MaterialTheme.typography.titleLarge, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    val missing = ordered.size - songs.size
                    Text(
                        listOf(
                            pluralStringResource(R.plurals.songs_count, ordered.size, ordered.size), formatDuration(songs.sumOf { it.durationMs }),
                            if (missing > 0) stringResource(R.string.playlist_missing_count, missing) else "",
                        ).filter { it.isNotBlank() }.joinToString(" · "),
                        style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 1, overflow = TextOverflow.Ellipsis,
                    )
                }
                IconButton(onClick = { actions.play(songs) }, enabled = songs.isNotEmpty()) { Icon(Icons.Rounded.PlayArrow, stringResource(R.string.play)) }
                IconButton(onClick = { actions.play(songs, shuffle = true) }, enabled = songs.isNotEmpty()) { Icon(Icons.Rounded.Shuffle, stringResource(R.string.shuffle_play)) }
                Box {
                    IconButton(onClick = { menu = true }) { Icon(Icons.Rounded.MoreVert, stringResource(R.string.more)) }
                    PlaylistMenu(list, matcher, menu, actions, onDismiss = { menu = false })
                }
            }
            if (ordered.isEmpty()) Text(
                stringResource(if (list.isFavorites) R.string.favorites_empty else R.string.playlist_empty),
                Modifier.padding(24.dp), style = MaterialTheme.typography.bodyLarge, color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            LazyColumn(Modifier.weight(1f), state = listState, contentPadding = PaddingValues(bottom = bottomPadding + 16.dp)) {
                itemsIndexed(rows, key = { _, row -> row.key }) { i, row ->
                    val song = found[row.key]
                    ReorderableSongRow(
                        song?.title ?: row.entry.title, if (song == null) stringResource(R.string.playlist_missing) else song.artist, song?.uri, song?.uri,
                        current = song != null && song.id.toString() == currentMediaId,
                        background = MaterialTheme.colorScheme.background,
                        dragged = reorder.isDragged(row.key), canRemove = !reorder.active, showRemove = true,
                        onClick = {
                            // Die Stelle zählt, nicht der Titel: Er kann mehrfach vorkommen.
                            val index = ordered.takeWhile { it.key != row.key }.count { found[it.key] != null }
                            if (song != null) actions.play(songs, index)
                        },
                        onRemove = { remove(row.key) },
                        actions = buildList {
                            if (i > 0) add(CustomAccessibilityAction(stringResource(R.string.move_up)) { move(row.key, -1) })
                            if (i < rows.lastIndex) add(CustomAccessibilityAction(stringResource(R.string.move_down)) { move(row.key, 1) })
                            add(CustomAccessibilityAction(stringResource(R.string.remove)) { remove(row.key) })
                        },
                        handle = Modifier.reorderHandle(reorder, row.key) { ordered.indexOfFirst { it.key == row.key } },
                        modifier = if (reorder.isDragged(row.key)) Modifier.reordered(reorder, row.key) else Modifier.animateItem(),
                        missing = song == null,
                    )
                }
            }
        }
        SnackbarHost(snackbar, Modifier.align(Alignment.BottomCenter).padding(bottom = bottomPadding))
    }
}

internal fun <T> List<T>.moved(from: Int, to: Int): List<T> = if (from == to) this else toMutableList().apply { add(to, removeAt(from)) }
