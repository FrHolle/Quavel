package strawberrytag.android.ui

import androidx.activity.compose.BackHandler
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.displayCutout
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.systemBars
import androidx.compose.foundation.layout.union
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.rounded.LibraryMusic
import androidx.compose.material.icons.rounded.Sell
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ShortNavigationBar
import androidx.compose.material3.ShortNavigationBarItem
import androidx.compose.material3.WideNavigationRail
import androidx.compose.material3.WideNavigationRailDefaults
import androidx.compose.material3.WideNavigationRailItem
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
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.saveable.rememberSaveableStateHolder
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.lifecycle.viewmodel.compose.viewModel
import strawberrytag.android.AppModel
import strawberrytag.android.R
import strawberrytag.android.text
import strawberrytag.android.analyzer.AnalyzerStyle
import strawberrytag.android.data.Album
import strawberrytag.android.data.Group
import strawberrytag.android.data.PlaylistMatcher
import strawberrytag.android.data.PlaylistStore
import strawberrytag.android.data.Song
import strawberrytag.android.playback.Enqueued
import strawberrytag.android.playback.PlaybackService
import strawberrytag.android.resume.AppResume
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.server.sync.ServerSync
import android.widget.Toast
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.res.stringResource
import kotlinx.coroutines.launch
import strawberrytag.android.server.isServer
import strawberrytag.android.tagging.TagEditorModel
import strawberrytag.android.ui.theme.StrawberryTheme
import strawberrytag.android.ui.theme.seedFromCover

@Composable
fun App(app: AppModel, dark: Boolean, onLockable: (Boolean) -> Unit, tagModel: TagEditorModel = viewModel(), tagChangesModel: TagChangesModel = viewModel(), radioModel: RadioModel = viewModel()) {
    val snapshot by app.snapshot.collectAsState()
    val playerState by app.player.state.collectAsState()
    var tab by rememberSaveable { mutableStateOf(0) }
    val stack = rememberSaveable(saver = pageStackSaver({ app.snapshot.value }, { app.server.state.value.enabled })) { mutableStateListOf<Page>() }
    var nowPlaying by rememberSaveable { mutableStateOf(false) }
    var editing by rememberSaveable { mutableStateOf(false) }
    var syncSettings by rememberSaveable { mutableStateOf(false) }
    var tagChanges by rememberSaveable { mutableStateOf(false) }
    var serverSettings by rememberSaveable { mutableStateOf(false) }
    var spokenSettings by rememberSaveable { mutableStateOf(false) }
    val prompt by AppResume.prompt.collectAsState()
    var settings by rememberSaveable { mutableStateOf(false) }
    var settingsPage by rememberSaveable { mutableStateOf(SettingsPage.Overview) }
    var coverColors by remember { mutableStateOf(app.prefs.coverColors) }
    val serverState by app.server.state.collectAsState()
    var spinning by remember { mutableStateOf(app.prefs.spinningDisc) }
    var lockScreenPlayer by remember { mutableStateOf(app.prefs.lockScreenPlayer) }
    var coverAnalyzer by remember { mutableStateOf(app.prefs.coverAnalyzer) }
    val theme by app.theme.collectAsState()
    var songSort by remember { mutableStateOf(app.prefs.songSort) }
    var albumSort by remember { mutableStateOf(app.prefs.albumSort) }
    val tagState by tagModel.state.collectAsState()

    // Nach dem Beenden durch Android ist nur gemerkt, dass der Tag-Editor offen war, nicht womit; leer soll er nicht erscheinen.
    LaunchedEffect(Unit) { if (editing && !tagState.loading && tagState.entries.isEmpty()) editing = false }

    // Nach dem Neustart der App: gespeicherte Seiten öffnen, sobald die Bibliothek geladen ist.
    LaunchedEffect(snapshot) {
        if (snapshot.loaded && stack.any { it is Page.Pending }) {
            val pages = resolvePages(stack, snapshot, serverState.enabled)
            stack.clear()
            stack.addAll(pages)
        }
    }

    // Warteschlange ganz geleert: Der große Player soll sich beim nächsten Titel nicht von selbst öffnen.
    LaunchedEffect(playerState.connected, playerState.hasMedia) {
        if (playerState.connected && !playerState.hasMedia) nowPlaying = false
    }

    LaunchedEffect(Unit) {
        tagModel.onSaved = { saved -> app.reload(saved) }
        tagChangesModel.onSaved = { saved -> app.reload(saved) }
    }

    // Farben aus dem Cover des laufenden Titels.
    val currentUri = artworkUriFor(playerState.current?.mediaId) ?: playerState.current?.uri
    val coverBitmap = rememberArtwork(currentUri, 128, playerState.artworkData)
    val seed = remember(coverBitmap, coverColors) { if (coverColors) seedFromCover(coverBitmap) else null }
    val currentSong = playerState.current?.mediaId?.let(app::songById)

    // Titel vom eigenen Server: Favorit und Playlist im Player.
    val context = LocalContext.current
    val resources = LocalResources.current
    val scope = rememberCoroutineScope()
    var playlistDialogFor by remember { mutableStateOf<String?>(null) }
    val serverTrackId = playerState.current?.uri?.let(ServerAccess::trackId)?.takeIf { serverState.enabled }
    // Favoriten laden, sobald ein Titel vom Server läuft, damit das Herz stimmt.
    LaunchedEffect(serverTrackId != null) { if (serverTrackId != null && serverState.starred == null) app.server.loadStarred() }
    // Playlists und Favoriten auf dem Gerät.
    val playlistStore = remember { PlaylistStore.get(context) }
    val playlists by playlistStore.lists.collectAsState()
    val matcher = remember(snapshot) { PlaylistMatcher(snapshot.songs) }
    val favorites = remember(playlists, matcher) { playlists.first { it.isFavorites }.entries.mapNotNullTo(HashSet()) { matcher.find(it)?.id } }
    var addToPlaylist by remember { mutableStateOf<List<Song>>(emptyList()) }
    val radioSaved by radioModel.saved.collectAsState()
    val radioMessage by radioModel.message.collectAsState()
    LaunchedEffect(radioMessage) {
        radioMessage?.let {
            Toast.makeText(context, it.resolve(resources), Toast.LENGTH_LONG).show()
            radioModel.messageShown()
        }
    }
    val track = playerState.radio?.let { station ->
        TrackUi(radioSaved.isFavorite(station), { radioModel.setFavorite(station, !radioSaved.isFavorite(station)) }, null)
    } ?: serverTrackId?.let { id ->
        TrackUi(
            favorite = id in serverState.starredIds,
            onToggleFavorite = {
                scope.launch {
                    app.server.setStarred(id, id !in serverState.starredIds)?.let { Toast.makeText(context, it.resolve(resources), Toast.LENGTH_SHORT).show() }
                }
            },
            onAddToPlaylist = { app.server.loadPlaylists(); playlistDialogFor = id },
        )
    } ?: currentSong?.let { song ->
        TrackUi(song.id in favorites, { playlistStore.setFavorite(song, song.id !in favorites) }, { addToPlaylist = listOf(song) })
    }

    // Fehler der Wiedergabe. Als Toast, weil er auch über dem großen Player zu sehen sein muss.
    val problem by PlaybackService.problem.collectAsState()
    LaunchedEffect(problem) {
        problem?.let {
            Toast.makeText(context, it.resolve(resources), Toast.LENGTH_LONG).show()
            PlaybackService.problemShown(it)
        }
    }

    // Meldung nach dem Einreihen, mit „Rückgängig“.
    val snackbar = remember { SnackbarHostState() }
    val keyboard = LocalSoftwareKeyboardController.current
    fun showEnqueued(enqueued: Enqueued?) {
        if (enqueued == null) return
        // Die Tastatur der Suche würde die Meldung verdecken.
        keyboard?.hide()
        snackbar.currentSnackbarData?.dismiss()
        scope.launch {
            val result = snackbar.showSnackbar(enqueued.message.resolve(resources), actionLabel = resources.getString(R.string.undo), duration = SnackbarDuration.Long)
            if (result == SnackbarResult.ActionPerformed) app.player.undo(enqueued)
        }
    }

    val actions = remember(app, keyboard) {
        object : LibraryActions {
            override fun play(songs: List<Song>, index: Int, shuffle: Boolean) = app.player.play(songs, index, shuffle)
            override fun playWork(songs: List<Song>, index: Int, positionMs: Long) = app.player.playWork(songs, index, positionMs)
            override fun playNext(songs: List<Song>) = showEnqueued(app.player.playNext(songs))
            override fun enqueue(songs: List<Song>) = showEnqueued(app.player.enqueue(songs))
            override fun addToPlaylist(songs: List<Song>) { addToPlaylist = songs.filterNot { it.isServer } }
            override fun editTags(songs: List<Song>) {
                // Titel vom Server lassen sich nicht bearbeiten, nur Dateien auf dem Gerät.
                val local = songs.filterNot { it.isServer }
                if (local.isNotEmpty()) { tagModel.open(local); editing = true }
            }
            override fun openAlbum(album: Album) { stack.add(Page.AlbumPage(album)) }
            override fun openGroup(kind: GroupKind, group: Group) { stack.add(Page.GroupPage(kind, group)) }
        }
    }

    // Etwas liegt über der Bibliothek und ihren Seiten; „Zurück“ gilt dann dafür.
    val coveredPlayer = editing || serverSettings || spokenSettings || syncSettings || tagChanges || settings
    val covered = coveredPlayer || nowPlaying

    // Nur der offen sichtbare große Player darf beim Sperren stehen bleiben.
    val lockable = lockScreenPlayer && nowPlaying && playerState.hasMedia && !coveredPlayer
    LaunchedEffect(lockable) { onLockable(lockable) }

    // Die Suche behielte sonst unter dem Tag-Editor oder einer Seite den Fokus und die Tastatur bliebe offen.
    val focusManager = LocalFocusManager.current
    LaunchedEffect(covered, stack.isNotEmpty()) {
        if (covered || stack.isNotEmpty()) {
            focusManager.clearFocus()
            keyboard?.hide()
        }
    }

    StrawberryTheme(seed, dark) {
        // Reiter, Suche und Scrollstelle der Bibliothek behalten, während eine Seite darüber offen ist.
        val tabStates = rememberSaveableStateHolder()
        val compact = rememberCompactHeight()
        // Ohne die Leiste unten reicht der Inhalt bis an den Rand mit der Gestenleiste.
        val navigationInset = if (compact) WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding() else 0.dp
        val bottomPadding = navigationInset + if (!playerState.hasMedia) 0.dp else if (compact) 72.dp else 88.dp
        Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
            Box(Modifier.fillMaxSize()) {
                Row(Modifier.fillMaxSize()) {
                    if (compact) {
                        WideNavigationRail(
                            colors = WideNavigationRailDefaults.colors(containerColor = MaterialTheme.colorScheme.surfaceContainer),
                            // Nicht safeDrawing: Das enthielte auch die Tastatur.
                            windowInsets = WindowInsets.systemBars.union(WindowInsets.displayCutout).only(WindowInsetsSides.Start + WindowInsetsSides.Vertical),
                        ) {
                            WideNavigationRailItem(tab == 0, { tab = 0; stack.clear() }, { Icon(Icons.Rounded.LibraryMusic, null) }, label = { Text(stringResource(R.string.library)) }, railExpanded = false)
                            WideNavigationRailItem(tab == 1, { tab = 1; stack.clear() }, { Icon(Icons.Rounded.Sell, null) }, label = { Text(stringResource(R.string.workshop), textAlign = TextAlign.Center) }, railExpanded = false)
                        }
                    }
                    Column(Modifier.weight(1f)) {
                        // Im Querformat liegen Kamera-Aussparung oder Tastenleiste an der Seite.
                        Box(Modifier.weight(1f).windowInsetsPadding(if (compact) WindowInsets.safeDrawing.only(WindowInsetsSides.End) else WindowInsets(0))) {
                            AnimatedContent(stack.lastOrNull() to tab, transitionSpec = { fadeIn(tween(200)) togetherWith fadeOut(tween(200)) }, label = "page", contentKey = { (page, t) -> page?.key to t }) { (page, t) ->
                                when (page) {
                                    is Page.AlbumPage -> {
                                        // Nach dem Speichern die frischen Daten des Albums zeigen.
                                        val album = snapshot.albums.firstOrNull { it.id == page.album.id } ?: page.album
                                        SongListScreen(
                                            album.title, listOf(album.artist, album.year.takeIf { it > 0 }?.toString().orEmpty()).filter { it.isNotBlank() }.joinToString(" · "),
                                            album.songs, album.coverSong.uri, numbered = true, playerState.current?.mediaId, actions,
                                            onBack = { stack.close(page) }, bottomPadding, canTreatAs = true,
                                        )
                                    }
                                    is Page.PlaylistPage -> {
                                        val list = playlists.firstOrNull { it.id == page.id }
                                        if (list != null) PlaylistScreen(list, matcher, playerState.current?.mediaId, actions, onBack = { stack.close(page) }, bottomPadding)
                                        else LaunchedEffect(Unit) {
                                            // Gelöscht, oder nach dem Neustart noch nicht gelesen.
                                            playlistStore.awaitRead()
                                            if (playlistStore.lists.value.none { it.id == page.id }) stack.remove(page)
                                        }
                                    }
                                    is Page.ServerPlaylistPage -> ServerPlaylistScreen(
                                        app.server, page.playlist, playerState.current?.mediaId, actions,
                                        onBack = { stack.close(page) }, bottomPadding,
                                    )
                                    is Page.ServerAlbumPage -> ServerAlbumScreen(
                                        app.server, page.album, playerState.current?.mediaId, actions,
                                        onBack = { stack.close(page) }, bottomPadding,
                                    )
                                    is Page.GroupPage -> {
                                        val songs = remember(page, snapshot) { groupSongs(page.kind, page.group, snapshot) }
                                        SongListScreen(
                                            groupTitle(page.kind, page.group).text(), groupSubtitle(page.kind, page.group), songs, null, numbered = false,
                                            playerState.current?.mediaId, actions, onBack = { stack.close(page) }, bottomPadding,
                                            folder = page.group.name, canTreatAs = snapshot.folders.any { it.name == page.group.name && it.name.isNotBlank() },
                                        )
                                    }
                                    is Page.Pending -> LoadingPage(onBack = { stack.close(page) })
                                    null -> tabStates.SaveableStateProvider(t) {
                                        when (t) {
                                            0 -> LibraryScreen(
                                                snapshot, playerState.current?.mediaId, actions, bottomPadding,
                                                onOpenSync = { syncSettings = true },
                                                onOpenSettings = { settingsPage = SettingsPage.Overview; settings = true },
                                                covered = covered,
                                                songSort = songSort, onSongSort = { songSort = it; app.prefs.songSort = it },
                                                albumSort = albumSort, onAlbumSort = { albumSort = it; app.prefs.albumSort = it },
                                                playlists = { query, padding ->
                                                    PlaylistsTab(playlists, snapshot.songs, matcher, query, padding, actions, onOpen = { stack.add(Page.PlaylistPage(it.id)) })
                                                },
                                                radio = { query, padding ->
                                                    // Erst beim Öffnen des Reiters fragen, und neu, wenn sich der Server ändert.
                                                    LaunchedEffect(serverState.enabled) { radioModel.loadServer(app.server) }
                                                    RadioTab(radioModel, query, playerState.current?.mediaId, padding, covered) { radioModel.play(it, app.player) }
                                                },
                                                server = if (!serverState.enabled) null else { query, padding ->
                                                    ServerLibraryTab(
                                                        app.server, serverState, query, playerState.current?.mediaId, actions, padding,
                                                        onOpenAlbum = { stack.add(Page.ServerAlbumPage(it)) },
                                                        onOpenPlaylist = { stack.add(Page.ServerPlaylistPage(it)) },
                                                        onOpenSettings = { serverSettings = true },
                                                        onContinueQueue = { queue ->
                                                            val songs = queue.tracks.map(ServerAccess::toSong)
                                                            if (ServerSync.heardLaterHere(queue)) app.player.play(songs, queue.index)
                                                            else app.player.playWork(songs, queue.index, queue.positionMs)
                                                        },
                                                    )
                                                },
                                            )
                                            else -> TagWorkshopScreen(snapshot, onOpen = { stack.add(Page.GroupPage(GroupKind.Check, it)) }, bottomPadding)
                                        }
                                    }
                                }
                            }
                            // Die Meldung steht über dem Miniplayer und verdeckt ihn nie.
                            Column(Modifier.align(Alignment.BottomCenter).padding(bottom = navigationInset)) {
                                SnackbarHost(snackbar)
                                MiniPlayer(playerState, app.player, onExpand = { nowPlaying = true }, compact = compact)
                            }
                        }
                        if (!compact) ShortNavigationBar(containerColor = MaterialTheme.colorScheme.surfaceContainer) {
                            ShortNavigationBarItem(tab == 0, { tab = 0; stack.clear() }, { Icon(Icons.Rounded.LibraryMusic, null) }, label = { Text(stringResource(R.string.library)) })
                            ShortNavigationBarItem(tab == 1, { tab = 1; stack.clear() }, { Icon(Icons.Rounded.Sell, null) }, label = { Text(stringResource(R.string.workshop)) })
                        }
                    }
                }

                AnimatedVisibility(
                    nowPlaying && playerState.hasMedia,
                    enter = slideInVertically(tween(350)) { it } + fadeIn(),
                    exit = slideOutVertically(tween(300)) { it } + fadeOut(),
                ) {
                    NowPlayingScreen(
                        playerState, app.player, currentSong,
                        spinningDisc = spinning,
                        onSpinningDiscChange = { spinning = it; app.prefs.spinningDisc = it },
                        // Unter dem Tag-Editor bleibt der Player bestehen, ist aber nicht zu sehen.
                        analyzer = if (editing || settings) AnalyzerStyle.Off else coverAnalyzer,
                        onCollapse = { nowPlaying = false },
                        onEditTags = { actions.editTags(listOf(it)) },
                        track = track,
                    )
                }

                AnimatedVisibility(editing, enter = slideInVertically { it } + fadeIn(), exit = slideOutVertically { it } + fadeOut()) {
                    // Die obere Leiste des Editors berücksichtigt die Statusleiste selbst.
                    Box(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background).navigationBarsPadding()) {
                        TagEditorScreen(tagModel, tagState, app.prefs, onClose = { editing = false })
                    }
                }

                AnimatedVisibility(settings, enter = slideInVertically { it } + fadeIn(), exit = slideOutVertically { it } + fadeOut()) {
                    Box(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background).navigationBarsPadding()) {
                        SettingsScreen(
                            page = settingsPage,
                            onPage = { settingsPage = it },
                            serverEnabled = serverState.enabled,
                            onClose = { settings = false },
                            onOpenServer = { serverSettings = true },
                            onOpenSync = { syncSettings = true },
                            onOpenSpokenWorks = { spokenSettings = true },
                            theme = theme,
                            onThemeChange = app::setTheme,
                            coverColors = coverColors,
                            onCoverColorsChange = { coverColors = it; app.prefs.coverColors = it },
                            spinningDisc = spinning,
                            onSpinningDiscChange = { spinning = it; app.prefs.spinningDisc = it },
                            lockScreenPlayer = lockScreenPlayer,
                            onLockScreenPlayerChange = { lockScreenPlayer = it; app.prefs.lockScreenPlayer = it },
                            coverAnalyzer = coverAnalyzer,
                            onCoverAnalyzerChange = { coverAnalyzer = it; app.prefs.coverAnalyzer = it },
                            onSettingsImported = {
                                spinning = app.prefs.spinningDisc
                                lockScreenPlayer = app.prefs.lockScreenPlayer
                                coverAnalyzer = app.prefs.coverAnalyzer
                                coverColors = app.prefs.coverColors
                                songSort = app.prefs.songSort
                                albumSort = app.prefs.albumSort
                                app.setTheme(app.prefs.themeMode)
                            },
                        )
                    }
                }

                AnimatedVisibility(spokenSettings, enter = slideInVertically { it } + fadeIn(), exit = slideOutVertically { it } + fadeOut()) {
                    Box(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background).navigationBarsPadding()) {
                        SpokenWorksSettings(snapshot, onClose = { spokenSettings = false })
                    }
                }

                AnimatedVisibility(syncSettings, enter = slideInVertically { it } + fadeIn(), exit = slideOutVertically { it } + fadeOut()) {
                    Box(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background).navigationBarsPadding()) {
                        SyncScreen(onClose = { syncSettings = false }, onOpenTags = { tagChanges = true })
                    }
                }

                AnimatedVisibility(tagChanges, enter = slideInVertically { it } + fadeIn(), exit = slideOutVertically { it } + fadeOut()) {
                    Box(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background).navigationBarsPadding()) {
                        TagChangesScreen(tagChangesModel, onClose = { tagChanges = false })
                    }
                }

                AnimatedVisibility(serverSettings, enter = slideInVertically { it } + fadeIn(), exit = slideOutVertically { it } + fadeOut()) {
                    Box(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.background).navigationBarsPadding()) {
                        ServerSettingsScreen(onClose = { serverSettings = false }, onChanged = { app.server.settingsChanged() })
                    }
                }
            }
        }

        // Über allem, auch über dem großen Player: Ohne Antwort geht es bald weiter.
        prompt?.let { Box(Modifier.fillMaxSize().navigationBarsPadding().padding(bottom = if (compact) 84.dp else 168.dp), contentAlignment = Alignment.BottomCenter) { ResumePromptCard(it) } }

        playlistDialogFor?.let { id ->
            PlaylistPicker(
                serverState.playlists?.map { it.name.ifBlank { stringResource(R.string.unnamed) } to it.songCount }, stringResource(R.string.playlists_empty),
                onPick = { index, name ->
                    val playlist = index?.let { serverState.playlists?.getOrNull(it) }
                    playlistDialogFor = null
                    scope.launch { Toast.makeText(context, app.server.addToPlaylist(listOf(id), playlist, name).resolve(resources), Toast.LENGTH_SHORT).show() }
                },
                onDismiss = { playlistDialogFor = null },
            )
        }

        if (addToPlaylist.isNotEmpty()) {
            val titles = playlists.map { it.title() }
            PlaylistPicker(
                playlists.mapIndexed { i, list -> titles[i] to list.entries.size }, stringResource(R.string.playlists_none),
                onPick = { index, name ->
                    if (index == null) playlistStore.create(name, addToPlaylist) else playlistStore.add(playlists[index].id, addToPlaylist)
                    addToPlaylist = emptyList()
                    val message = if (index == null) resources.getString(R.string.playlist_created, name.trim()) else resources.getString(R.string.playlist_added, titles[index])
                    Toast.makeText(context, message, Toast.LENGTH_SHORT).show()
                },
                onDismiss = { addToPlaylist = emptyList() },
            )
        }

        BackHandler(enabled = !editing && (covered || stack.isNotEmpty())) {
            if (serverSettings) serverSettings = false else if (spokenSettings) spokenSettings = false else if (tagChanges) tagChanges = false else if (syncSettings) syncSettings = false else if (settings && settingsPage != SettingsPage.Overview) settingsPage = SettingsPage.Overview else if (settings) settings = false else if (nowPlaying) nowPlaying = false else stack.removeLastOrNull()
        }
    }
}

/** Steht nach dem Neustart kurz da, bis die Bibliothek geladen und die gespeicherte Seite gefunden ist. */
@Composable
private fun LoadingPage(onBack: () -> Unit) {
    Column(Modifier.fillMaxSize().statusBarsPadding().padding(16.dp)) {
        IconButton(onClick = onBack) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, stringResource(R.string.back)) }
        LoadingIndicator()
    }
}
