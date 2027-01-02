package strawberrytag.android.ui

import androidx.activity.compose.BackHandler
import androidx.annotation.StringRes
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.GridItemSpan
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.automirrored.rounded.PlaylistAdd
import androidx.compose.material.icons.automirrored.rounded.Sort
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.Folder
import androidx.compose.material.icons.rounded.MoreVert
import androidx.compose.material.icons.rounded.Person
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.Sell
import androidx.compose.material.icons.rounded.Shuffle
import androidx.compose.material.icons.rounded.Style
import androidx.compose.material.icons.rounded.Sync
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.PrimaryScrollableTabRow
import androidx.compose.material3.Surface
import androidx.compose.material3.Tab
import androidx.compose.material3.Text
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.TopAppBarDefaults
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.Saver
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import strawberrytag.android.R
import strawberrytag.android.text
import strawberrytag.android.data.Album
import strawberrytag.android.data.AlbumSort
import strawberrytag.android.data.Group
import strawberrytag.android.data.LibrarySnapshot
import strawberrytag.android.data.Song
import strawberrytag.android.data.PlayHistory
import strawberrytag.android.data.SongSort
import strawberrytag.android.data.formatDuration
import strawberrytag.android.sync.AppSync

/** Aktionen, die die Bibliothek auslösen kann. */
interface LibraryActions {
    fun play(songs: List<Song>, index: Int = 0, shuffle: Boolean = false)
    /** Hörwerk ab dieser Stelle, ohne Rückfrage. */
    fun playWork(songs: List<Song>, index: Int, positionMs: Long)
    fun playNext(songs: List<Song>)
    fun enqueue(songs: List<Song>)
    fun addToPlaylist(songs: List<Song>)
    fun editTags(songs: List<Song>)
    fun openAlbum(album: Album)
    fun openGroup(kind: GroupKind, group: Group)
}

/** Reiter der Bibliothek in der Reihenfolge der Anzeige. */
private enum class LibraryTab(@get:StringRes val label: Int) {
    Songs(R.string.tab_songs), Playlists(R.string.tab_playlists), SpokenWorks(R.string.spoken_word), Albums(R.string.tab_albums), Artists(R.string.tab_artists),
    Genres(R.string.tab_genres), Folders(R.string.tab_folders), Radio(R.string.radio_title), Server(R.string.tab_server)
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun LibraryScreen(
    snapshot: LibrarySnapshot,
    currentMediaId: String?,
    actions: LibraryActions,
    bottomPadding: androidx.compose.ui.unit.Dp,
    onOpenSync: () -> Unit = {},
    onOpenSettings: () -> Unit = {},
    /** Etwas anderes liegt darüber; „Zurück“ gehört dann nicht der Bibliothek. */
    covered: Boolean = false,
    songSort: SongSort = SongSort.Name,
    onSongSort: (SongSort) -> Unit = {},
    albumSort: AlbumSort = AlbumSort.Name,
    onAlbumSort: (AlbumSort) -> Unit = {},
    playlists: @Composable (query: String, padding: PaddingValues) -> Unit = { _, _ -> },
    radio: @Composable (query: String, padding: PaddingValues) -> Unit = { _, _ -> },
    server: (@Composable (query: String, padding: PaddingValues) -> Unit)? = null,
) {
    // Der Bereich „Server“ erscheint nur, wenn die Anbindung eingeschaltet ist.
    val tabs = if (server != null) LibraryTab.entries else LibraryTab.entries - LibraryTab.Server
    var tab by rememberSaveable { mutableStateOf(0) }
    var query by rememberSaveable { mutableStateOf("") }
    var searching by rememberSaveable { mutableStateOf(false) }
    var selection by rememberSaveable(stateSaver = selectionSaver) { mutableStateOf(emptySet()) }
    val q = query.trim()
    val works = rememberSpokenWorks(snapshot)

    val context = LocalContext.current
    val history by remember { PlayHistory.get(context) }.played.collectAsState()
    // Nur bei dieser Sortierung ändert ein gehörter Titel die Liste.
    val played = if (songSort == SongSort.Played) history else emptyMap()
    val stats by AppSync.stats.collectAsState()
    val sortStats = if (songSort in listOf(SongSort.Played, SongSort.Rating, SongSort.PlayCount)) stats else emptyMap()
    val sortedSongs = remember(snapshot, songSort, played, sortStats) { songSort.sort(snapshot.songs, played, sortStats) }
    val sortedAlbums = remember(snapshot, albumSort) { albumSort.sort(snapshot.albums) }
    val songs = remember(sortedSongs, q) {
        if (q.isEmpty()) sortedSongs else sortedSongs.filter {
            it.title.contains(q, true) || it.artist.contains(q, true) || it.album.contains(q, true) || it.displayName.contains(q, true)
        }
    }

    // Gelöschte Titel aus der Auswahl nehmen, aber erst, wenn die Bibliothek geladen ist.
    LaunchedEffect(snapshot) {
        if (snapshot.loaded && selection.isNotEmpty()) selection = selection intersect snapshot.songs.map { it.id }.toSet()
    }
    BackHandler(enabled = selection.isNotEmpty() && !covered) { selection = emptySet() }
    // Beim Auswählen zählt die Liste, die Tastatur der Suche würde sie halb verdecken.
    val focusManager = LocalFocusManager.current
    LaunchedEffect(selection.isNotEmpty()) { if (selection.isNotEmpty()) focusManager.clearFocus() }

    val compact = rememberCompactHeight()
    val tabRow = @Composable { modifier: Modifier ->
        PrimaryScrollableTabRow(selectedTabIndex = tab.coerceAtMost(tabs.lastIndex), modifier = modifier, edgePadding = 16.dp, containerColor = Color.Transparent, divider = {}) {
            tabs.forEachIndexed { i, t -> Tab(selected = tab == i, onClick = { tab = i }, text = { Text(stringResource(t.label)) }, unselectedContentColor = MaterialTheme.colorScheme.onSurfaceVariant) }
        }
    }

    Column(Modifier.fillMaxSize()) {
        val selected = remember(sortedSongs, selection) { if (selection.isEmpty()) emptyList() else sortedSongs.filter { it.id in selection } }
        var rating by remember { mutableStateOf(emptyList<Song>()) }
        if (rating.isNotEmpty()) {
            val common = rating.map { stats[it.id]?.rating ?: 0.0 }.distinct().singleOrNull() ?: 0.0
            RatingDialog(rating.size, common, onRate = { AppSync.rate(rating.map { s -> s.id }, it); selection = emptySet() }, onDismiss = { rating = emptyList() })
        }
        if (selected.isNotEmpty()) {
            SelectionBar(
                count = selected.size,
                onClear = { selection = emptySet() },
                onPlay = { actions.play(selected); selection = emptySet() },
                onPlayNext = { actions.playNext(selected); selection = emptySet() },
                onEnqueue = { actions.enqueue(selected); selection = emptySet() },
                onPlaylist = { actions.addToPlaylist(selected); selection = emptySet() },
                onTags = { actions.editTags(selected); selection = emptySet() },
                onRate = { rating = selected },
            )
        } else {
            // Bei wenig Höhe stehen die Reiter statt der Überschrift neben den Knöpfen.
            Row(Modifier.statusBarsPadding().padding(start = if (compact) 0.dp else 20.dp, end = 8.dp, top = if (compact) 0.dp else 12.dp), verticalAlignment = Alignment.CenterVertically) {
                if (compact) tabRow(Modifier.weight(1f))
                else Text(stringResource(R.string.library), style = MaterialTheme.typography.headlineMediumEmphasized, modifier = Modifier.weight(1f))
                IconButton(onClick = onOpenSettings) { Icon(Icons.Rounded.Settings, stringResource(R.string.settings)) }
                IconButton(onClick = onOpenSync) { Icon(Icons.Rounded.Sync, stringResource(R.string.sync_title)) }
                IconButton(onClick = { searching = !searching; if (!searching) query = "" }) {
                    Icon(if (searching) Icons.Rounded.Close else Icons.Rounded.Search, stringResource(R.string.search))
                }
            }
        }
        // Bei wenig Höhe weichen Suchfeld und Reiter der Auswahl, sonst bliebe kaum ein Titel sichtbar.
        if (searching && !(compact && selected.isNotEmpty())) {
            val focus = remember { FocusRequester() }
            // Beim Zurückkehren zu einer Suche mit Text bleibt die Tastatur zu.
            LaunchedEffect(Unit) { if (query.isEmpty()) focus.requestFocus() }
            OutlinedTextField(
                query, { query = it },
                Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 4.dp).focusRequester(focus),
                placeholder = { Text(stringResource(when (tabs.getOrNull(tab)) { LibraryTab.Server -> R.string.search_server_hint; LibraryTab.Radio -> R.string.radio_filter_hint; else -> R.string.search_hint })) },
                singleLine = true, shape = RoundedCornerShape(28.dp),
                leadingIcon = { Icon(Icons.Rounded.Search, null) },
            )
        }
        LaunchedEffect(tabs.size) { if (tab >= tabs.size) tab = 0 }
        if (!compact) tabRow(Modifier)
        val contentPadding = PaddingValues(start = 8.dp, end = 8.dp, top = 8.dp, bottom = bottomPadding + 16.dp)
        when (tabs.getOrNull(tab)) {
            LibraryTab.Songs -> LazyColumn(contentPadding = contentPadding) {
                if (q.isEmpty()) item { ContinueRow(works.works, actions) }
                item {
                    Row(Modifier.padding(start = 8.dp, top = 4.dp, bottom = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                        FlowRow(Modifier.weight(1f), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            Button(onClick = { actions.play(songs, 0, shuffle = true) }, enabled = songs.isNotEmpty()) {
                                Icon(Icons.Rounded.Shuffle, null, Modifier.size(18.dp)); Spacer(Modifier.width(6.dp)); Text(stringResource(R.string.shuffle_play), maxLines = 1)
                            }
                            FilledTonalButton(onClick = { actions.play(songs) }, enabled = songs.isNotEmpty()) {
                                Icon(Icons.Rounded.PlayArrow, null, Modifier.size(18.dp)); Spacer(Modifier.width(6.dp)); Text(pluralStringResource(R.plurals.songs_count, songs.size, songs.size), maxLines = 1)
                            }
                        }
                        SortButton(SongSort.entries, songSort, { stringResource(it.label) }, onSongSort)
                    }
                }
                if (q.isNotEmpty() && songs.isEmpty()) item { NothingFound(q) }
                items(songs, key = { it.id }) { s ->
                    SongRow(
                        s,
                        playing = s.id.toString() == currentMediaId,
                        selected = s.id in selection,
                        rating = stats[s.id]?.rating ?: 0.0,
                        onClick = {
                            if (selection.isNotEmpty()) selection = selection.toggle(s.id)
                            else actions.play(songs, songs.indexOf(s))
                        },
                        onLongClick = { selection = selection.toggle(s.id) },
                    )
                }
            }
            LibraryTab.Playlists -> playlists(q, contentPadding)
            LibraryTab.SpokenWorks -> SpokenWorksTab(works, q, contentPadding, actions)
            LibraryTab.Albums -> AlbumGrid(sortedAlbums.filter { q.isEmpty() || it.title.contains(q, true) || it.artist.contains(q, true) }, q, albumSort, onAlbumSort, contentPadding, actions)
            LibraryTab.Artists -> GroupList(snapshot.artists.filter { q.isEmpty() || it.name.contains(q, true) }, q, GroupKind.Artist, Icons.Rounded.Person, contentPadding, actions)
            LibraryTab.Genres -> GroupList(snapshot.genres.filter { q.isEmpty() || groupTitle(GroupKind.Genre, it).text().contains(q, true) }, q, GroupKind.Genre, Icons.Rounded.Style, contentPadding, actions)
            LibraryTab.Folders -> GroupList(snapshot.folders.filter { q.isEmpty() || it.name.contains(q, true) }, q, GroupKind.Folder, Icons.Rounded.Folder, contentPadding, actions)
            LibraryTab.Radio -> radio(q, contentPadding)
            LibraryTab.Server -> server?.invoke(q, contentPadding)
            null -> Unit
        }
    }
}

/** Nur die IDs, je 8 Byte. */
private val selectionSaver = Saver<Set<Long>, LongArray>(save = { it.toLongArray() }, restore = { it.toSet() })

private fun Set<Long>.toggle(id: Long) = if (id in this) this - id else this + id

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun SelectionBar(count: Int, onClear: () -> Unit, onPlay: () -> Unit, onPlayNext: () -> Unit, onEnqueue: () -> Unit, onPlaylist: () -> Unit, onTags: () -> Unit, onRate: () -> Unit) {
    var menu by remember { mutableStateOf(false) }
    TopAppBar(
        title = { Text("$count", maxLines = 1) },
        navigationIcon = { IconButton(onClick = onClear) { Icon(Icons.Rounded.Close, stringResource(R.string.clear_selection)) } },
        actions = {
            IconButton(onClick = onPlay) { Icon(Icons.Rounded.PlayArrow, stringResource(R.string.play)) }
            IconButton(onClick = onPlaylist) { Icon(Icons.AutoMirrored.Rounded.PlaylistAdd, stringResource(R.string.add_to_playlist)) }
            FilledTonalButton(onClick = onTags) {
                Icon(Icons.Rounded.Sell, null, Modifier.size(18.dp)); Spacer(Modifier.width(6.dp)); Text(stringResource(R.string.tags))
            }
            Box {
                IconButton(onClick = { menu = true }) { Icon(Icons.Rounded.MoreVert, stringResource(R.string.more)) }
                DropdownMenu(menu, { menu = false }) {
                    DropdownMenuItem(text = { Text(stringResource(R.string.play_next)) }, onClick = { menu = false; onPlayNext() })
                    DropdownMenuItem(text = { Text(stringResource(R.string.enqueue)) }, onClick = { menu = false; onEnqueue() })
                    DropdownMenuItem(text = { Text(stringResource(R.string.rate)) }, onClick = { menu = false; onRate() })
                }
            }
        },
        colors = TopAppBarDefaults.topAppBarColors(containerColor = MaterialTheme.colorScheme.primaryContainer),
    )
}

/** Knopf mit Menü für die Reihenfolge; die gewählte ist angehakt. */
@Composable
private fun <T> SortButton(choices: List<T>, selected: T, label: @Composable (T) -> String, onPick: (T) -> Unit) {
    var menu by remember { mutableStateOf(false) }
    Box {
        IconButton(onClick = { menu = true }) { Icon(Icons.AutoMirrored.Rounded.Sort, stringResource(R.string.sort_current, label(selected))) }
        DropdownMenu(menu, { menu = false }) {
            choices.forEach { choice ->
                val checked = choice == selected
                DropdownMenuItem(
                    text = { Text(label(choice)) },
                    onClick = { menu = false; onPick(choice) },
                    modifier = Modifier.semantics { this.selected = checked },
                    trailingIcon = if (checked) { { Icon(Icons.Rounded.Check, null) } } else null,
                )
            }
        }
    }
}

/** Hinweis statt einer leeren Seite, wenn die Suche nichts findet; Screenreader lesen ihn vor. */
@Composable
fun NothingFound(query: String) {
    Text(
        stringResource(R.string.search_nothing_found, query),
        Modifier.fillMaxWidth().padding(24.dp).semantics { liveRegion = LiveRegionMode.Polite },
        style = MaterialTheme.typography.bodyLarge, color = MaterialTheme.colorScheme.onSurfaceVariant, textAlign = TextAlign.Center,
    )
}

/** Menü beim langen Drücken auf Alben und Gruppen. */
@Composable
private fun SongsMenu(expanded: Boolean, songs: List<Song>, actions: LibraryActions, onDismiss: () -> Unit) {
    @Composable
    fun entry(text: String, onClick: () -> Unit) = DropdownMenuItem(text = { Text(text) }, onClick = { onDismiss(); onClick() })

    DropdownMenu(expanded, onDismiss) {
        entry(stringResource(R.string.play)) { actions.play(songs) }
        entry(stringResource(R.string.play_next)) { actions.playNext(songs) }
        entry(stringResource(R.string.enqueue)) { actions.enqueue(songs) }
        entry(stringResource(R.string.add_to_playlist)) { actions.addToPlaylist(songs) }
        entry(stringResource(R.string.edit_tags)) { actions.editTags(songs) }
    }
}

@OptIn(ExperimentalFoundationApi::class)
@Composable
private fun AlbumGrid(albums: List<Album>, query: String, sort: AlbumSort, onSort: (AlbumSort) -> Unit, padding: PaddingValues, actions: LibraryActions) {
    LazyVerticalGrid(GridCells.Adaptive(160.dp), contentPadding = padding, horizontalArrangement = Arrangement.spacedBy(4.dp)) {
        item(span = { GridItemSpan(maxLineSpan) }) {
            Row(Modifier.padding(start = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                Text(pluralStringResource(R.plurals.albums_count, albums.size, albums.size), Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                SortButton(AlbumSort.entries, sort, { stringResource(it.label) }, onSort)
            }
        }
        if (query.isNotEmpty() && albums.isEmpty()) item(span = { GridItemSpan(maxLineSpan) }) { NothingFound(query) }
        items(albums, key = { it.id }) { a ->
            var menu by remember { mutableStateOf(false) }
            Box {
                Column(
                    Modifier
                        .padding(6.dp)
                        .combinedClickable(onClick = { actions.openAlbum(a) }, onLongClickLabel = stringResource(R.string.open_menu), onLongClick = { menu = true }),
                ) {
                    ArtworkImage(a.coverSong.uri, Modifier.fillMaxWidth().aspectRatio(1f), RoundedCornerShape(18.dp), sizePx = 400)
                    Spacer(Modifier.height(6.dp))
                    Text(a.title.ifBlank { stringResource(R.string.unknown_album) }, maxLines = 1, overflow = TextOverflow.Ellipsis, fontWeight = FontWeight.SemiBold)
                    Text(a.artist, maxLines = 1, overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                }
                SongsMenu(menu, a.songs, actions) { menu = false }
            }
        }
    }
}

@OptIn(ExperimentalFoundationApi::class)
@Composable
private fun GroupList(groups: List<Group>, query: String, kind: GroupKind, icon: androidx.compose.ui.graphics.vector.ImageVector, padding: PaddingValues, actions: LibraryActions) {
    val isPath = kind == GroupKind.Folder
    LazyColumn(contentPadding = padding) {
        if (query.isNotEmpty() && groups.isEmpty()) item { NothingFound(query) }
        items(groups, key = { it.name }) { g ->
            var menu by remember { mutableStateOf(false) }
            Box {
                Row(
                    Modifier.fillMaxWidth()
                        .combinedClickable(onClick = { actions.openGroup(kind, g) }, onLongClickLabel = stringResource(R.string.open_menu), onLongClick = { menu = true })
                        .padding(horizontal = 12.dp, vertical = 10.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Surface(shape = RoundedCornerShape(14.dp), color = MaterialTheme.colorScheme.secondaryContainer, modifier = Modifier.size(48.dp)) {
                        Box(contentAlignment = Alignment.Center) { Icon(icon, null) }
                    }
                    Spacer(Modifier.width(14.dp))
                    Column(Modifier.weight(1f)) {
                        // Bei Ordnern steht der Ordnername vorn, der übergeordnete Pfad darunter.
                        val title = groupTitle(kind, g).text()
                        val parent = if (isPath) g.name.substringBeforeLast('/', "") else ""
                        Text(title.ifBlank { stringResource(R.string.unknown) }, maxLines = 1, overflow = TextOverflow.Ellipsis, fontWeight = FontWeight.Medium)
                        Text(
                            listOf(parent, pluralStringResource(R.plurals.songs_count, g.songs.size, g.songs.size)).filter { it.isNotBlank() }.joinToString(" · "),
                            maxLines = 1, overflow = TextOverflow.Ellipsis,
                            style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                }
                SongsMenu(menu, g.songs, actions) { menu = false }
            }
        }
    }
}

/** Album oder Gruppe: großes Cover, Abspielen, Zufall und Tags für alle. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun SongListScreen(
    title: String,
    subtitle: String,
    songs: List<Song>,
    coverUri: android.net.Uri?,
    numbered: Boolean,
    currentMediaId: String?,
    actions: LibraryActions,
    onBack: () -> Unit,
    bottomPadding: androidx.compose.ui.unit.Dp,
    /** Aus bei Titeln vom Server: Deren Tags lassen sich hier nicht bearbeiten. */
    canEditTags: Boolean = true,
    /** Ordner dieser Seite; dann gilt „Behandeln als …“ für den Ordner statt für das Album. */
    folder: String? = null,
    canTreatAs: Boolean = false,
) {
    val stats by AppSync.stats.collectAsState()
    LazyColumn(Modifier.fillMaxSize(), contentPadding = PaddingValues(bottom = bottomPadding + 16.dp)) {
        item {
            val details = @Composable {
                Text(title.ifBlank { stringResource(R.string.unknown) }, style = MaterialTheme.typography.headlineSmall)
                Text(
                    listOf(subtitle, pluralStringResource(R.plurals.songs_count, songs.size, songs.size), formatDuration(songs.sumOf { it.durationMs })).filter { it.isNotBlank() }.joinToString(" · "),
                    style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                Row(Modifier.padding(vertical = 12.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button(onClick = { actions.play(songs) }) { Icon(Icons.Rounded.PlayArrow, null); Spacer(Modifier.width(4.dp)); Text(stringResource(R.string.play)) }
                    FilledTonalButton(onClick = { actions.play(songs, shuffle = true) }) { Icon(Icons.Rounded.Shuffle, null) }
                    if (canEditTags) FilledTonalButton(onClick = { actions.editTags(songs) }) {
                        Icon(Icons.Rounded.Sell, null, Modifier.size(18.dp)); Spacer(Modifier.width(6.dp)); Text(stringResource(R.string.tags))
                    }
                }
                if (canTreatAs && songs.isNotEmpty()) TreatAsButton(songs, folder)
            }
            if (rememberCompactHeight()) {
                // Bei wenig Höhe steht das Cover neben dem Text, sonst füllt es den ganzen Bildschirm.
                Row(Modifier.statusBarsPadding().padding(end = 16.dp, bottom = 8.dp)) {
                    IconButton(onClick = onBack) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, stringResource(R.string.back)) }
                    if (coverUri != null) {
                        ArtworkImage(coverUri, Modifier.padding(top = 8.dp, end = 16.dp).size(144.dp), RoundedCornerShape(20.dp), sizePx = 512)
                    }
                    Column(Modifier.weight(1f).padding(top = 8.dp)) { details() }
                }
            } else {
                Column(Modifier.statusBarsPadding().padding(horizontal = 16.dp)) {
                    IconButton(onClick = onBack) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, stringResource(R.string.back)) }
                    if (coverUri != null) {
                        ArtworkImage(coverUri, Modifier.padding(horizontal = 40.dp, vertical = 8.dp).fillMaxWidth().aspectRatio(1f), RoundedCornerShape(28.dp), sizePx = 800)
                    }
                    details()
                }
            }
        }
        items(songs, key = { it.id }) { s ->
            SongRow(
                s, Modifier.padding(horizontal = 8.dp),
                playing = s.id.toString() == currentMediaId, showArt = !numbered, rating = stats[s.id]?.rating ?: 0.0,
                onClick = { actions.play(songs, songs.indexOf(s)) },
                onLongClick = { if (canEditTags) actions.editTags(listOf(s)) },
            )
        }
    }
}
