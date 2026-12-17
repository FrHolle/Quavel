package strawberrytag.android.ui

import android.app.Activity
import android.content.Context
import android.content.ContextWrapper
import android.view.WindowManager
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.GridItemSpan
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material3.Button
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.FilterChip
import androidx.compose.material3.ListItem
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Shuffle
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.material3.Card
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.autofill.ContentType
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.semantics.contentType
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch
import strawberrytag.android.data.Song
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.server.ServerAlbum
import strawberrytag.android.server.ServerPlaylist
import strawberrytag.android.data.formatDuration
import strawberrytag.android.server.ServerCredentials
import strawberrytag.android.server.ServerLibrary
import strawberrytag.android.server.SubsonicClient

private tailrec fun Context.activity(): Activity? = when (this) {
    is Activity -> this
    is ContextWrapper -> baseContext.activity()
    else -> null
}

/** Solange die Seite offen ist: keine Bildschirmfotos, keine Vorschau in den letzten Apps. */
@Composable
private fun SecureWindow() {
    val activity = LocalContext.current.activity()
    DisposableEffect(activity) {
        activity?.window?.addFlags(WindowManager.LayoutParams.FLAG_SECURE)
        onDispose { activity?.window?.clearFlags(WindowManager.LayoutParams.FLAG_SECURE) }
    }
}

/** Einstellungen für den eigenen Server. Die Zugangsdaten werden erst nach erfolgreicher Prüfung gespeichert. */
@Composable
fun ServerSettingsScreen(onClose: () -> Unit, onChanged: () -> Unit) {
    SecureWindow()
    val scope = rememberCoroutineScope()
    var stored by remember { mutableStateOf(ServerAccess.credentials()) }
    var enabled by remember { mutableStateOf(ServerAccess.enabled) }
    var url by remember { mutableStateOf(stored.url) }
    var user by remember { mutableStateOf(stored.user) }
    // Das gespeicherte Passwort wird nie angezeigt; leer lassen behält es.
    var password by remember { mutableStateOf("") }
    var busy by remember { mutableStateOf(false) }
    var message by remember { mutableStateOf<String?>(null) }
    var error by remember { mutableStateOf(false) }
    val hasStoredPassword = stored.password.isNotEmpty()

    fun check() {
        val normalized = SubsonicClient.normalizeServerUrl(url)
        if (normalized == null) {
            message = "Bitte eine HTTPS-Adresse eintragen, z. B. https://musik.example.org"
            error = true
            return
        }
        val sameServer = normalized == stored.url && user.trim() == stored.user
        // Das gespeicherte Passwort gilt nur für denselben Server und Benutzer, sonst ginge es an einen anderen Server.
        val pw = password.ifEmpty { if (sameServer) stored.password else "" }
        if (user.isBlank() || pw.isEmpty()) {
            message = "Benutzername und Passwort fehlen"
            error = true
            return
        }
        val credentials = ServerCredentials(normalized, user.trim(), pw)
        busy = true
        message = null
        scope.launch {
            try {
                val type = SubsonicClient(credentials).verify()
                ServerAccess.save(credentials, type)
                stored = credentials
                password = ""
                url = normalized
                enabled = true
                message = "Verbunden und gespeichert"
                error = false
                onChanged()
            } catch (e: Exception) {
                message = ServerLibrary.message(e)
                error = true
            } finally {
                busy = false
            }
        }
    }

    Column(Modifier.fillMaxSize().statusBarsPadding().verticalScroll(rememberScrollState())) {
        Row(Modifier.padding(start = 4.dp, end = 16.dp, top = 8.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = onClose) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, "Zurück") }
            Text("Eigener Server", style = MaterialTheme.typography.headlineSmall)
        }
        Column(Modifier.padding(horizontal = 20.dp, vertical = 8.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Text(
                "Musik von einem Server mit Subsonic-Schnittstelle streamen, z. B. Funkwhale, Navidrome oder Gonic. " +
                    "Ist die Anbindung eingeschaltet, verbindet sich die App mit diesem Server, sobald du den Bereich „Server“ " +
                    "öffnest oder einen Titel von dort abspielst. Sonst spricht sie nicht mit ihm.",
                style = MaterialTheme.typography.bodyMedium,
            )
            Card(Modifier.fillMaxWidth()) {
                Text(
                    "Funkwhale: Unter Einstellungen → „Subsonic API password“ ein eigenes Passwort anfordern und hier eintragen, " +
                        "nicht das Kontopasswort. Es lässt sich dort jederzeit widerrufen.",
                    Modifier.padding(16.dp),
                    style = MaterialTheme.typography.bodySmall,
                )
            }
            Text(
                "Sicherheit: nur HTTPS. Gesendet wird nie das Passwort selbst, sondern bei jeder Anfrage ein neuer Einmal-Token. " +
                    "Adresse, Benutzername und Passwort liegen verschlüsselt mit einem Schlüssel aus dem Android-Keystore auf dem Gerät, " +
                    "werden nicht gesichert und nicht auf ein neues Gerät übertragen. Bildschirmfotos sind auf dieser Seite gesperrt.",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )

            OutlinedTextField(
                url, { url = it; message = null },
                Modifier.fillMaxWidth(),
                label = { Text("Server-Adresse") },
                placeholder = { Text("https://musik.example.org") },
                singleLine = true,
                keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri, autoCorrectEnabled = false),
            )
            OutlinedTextField(
                user, { user = it; message = null },
                Modifier.fillMaxWidth().semantics { contentType = ContentType.Username },
                label = { Text("Benutzername") },
                singleLine = true,
                keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Email, autoCorrectEnabled = false),
            )
            OutlinedTextField(
                password, { password = it; message = null },
                Modifier.fillMaxWidth().semantics { contentType = ContentType.Password },
                label = { Text(if (hasStoredPassword) "Passwort (gespeichert, leer lassen zum Behalten)" else "Passwort") },
                singleLine = true,
                visualTransformation = PasswordVisualTransformation(),
                keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password, autoCorrectEnabled = false),
            )

            message?.let {
                Text(it, color = if (error) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.primary, style = MaterialTheme.typography.bodyMedium)
            }

            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                Button(onClick = ::check, enabled = !busy) { Text(if (enabled) "Prüfen und speichern" else "Prüfen und einschalten") }
                if (busy) CircularProgressIndicator(Modifier.size(24.dp))
            }
            if (enabled) {
                OutlinedButton(onClick = { ServerAccess.disable(); enabled = false; message = "Ausgeschaltet, Zugangsdaten bleiben gespeichert"; error = false; onChanged() }, enabled = !busy) {
                    Text("Ausschalten")
                }
            }
            if (stored.complete || enabled) {
                TextButton(
                    onClick = {
                        ServerAccess.forget()
                        stored = ServerCredentials("", "", "")
                        enabled = false; url = ""; user = ""; password = ""
                        message = "Zugangsdaten vom Gerät gelöscht"; error = false
                        onChanged()
                    },
                    enabled = !busy,
                ) { Text("Zugangsdaten löschen") }
            }
        }
    }
}

/** Bereich „Server“ in der Bibliothek: Alben des Servers, bei einer Suche Treffer vom Server. */
@OptIn(ExperimentalFoundationApi::class)
@Composable
fun ServerLibraryTab(
    library: ServerLibrary,
    state: ServerLibrary.State,
    query: String,
    currentMediaId: String?,
    actions: LibraryActions,
    padding: PaddingValues,
    onOpenAlbum: (ServerAlbum) -> Unit,
    onOpenPlaylist: (ServerPlaylist) -> Unit,
    onOpenSettings: () -> Unit,
) {
    var view by rememberSaveable { mutableStateOf(ServerView.Albums) }
    LaunchedEffect(view, state.enabled) {
        when (view) {
            ServerView.Favorites -> library.loadStarred()
            ServerView.Playlists -> library.loadPlaylists()
            ServerView.Albums -> Unit
        }
    }
    LaunchedEffect(state.enabled) { library.loadIfNeeded() }
    LaunchedEffect(query) { library.search(query) }

    if (!state.enabled) {
        Column(Modifier.fillMaxSize().padding(24.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Text("Kein Server eingerichtet.", style = MaterialTheme.typography.bodyLarge)
            Button(onClick = onOpenSettings) { Text("Server einrichten") }
        }
        return
    }

    val search = state.search
    val showSearch = query.isNotBlank()
    val albums = when {
        showSearch -> search?.albums.orEmpty()
        view == ServerView.Albums -> state.albums
        else -> emptyList()
    }
    val songs: List<Song> = when {
        showSearch -> search?.tracks.orEmpty().map(ServerAccess::toSong)
        view == ServerView.Favorites -> state.starred.orEmpty()
        else -> emptyList()
    }
    val playlists = if (!showSearch && view == ServerView.Playlists) state.playlists.orEmpty() else emptyList()

    LazyVerticalGrid(GridCells.Adaptive(160.dp), contentPadding = padding, horizontalArrangement = Arrangement.spacedBy(4.dp)) {
        item(span = { GridItemSpan(maxLineSpan) }) {
            Column(Modifier.padding(horizontal = 8.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text(
                        when {
                            showSearch && state.searching -> "Suche auf dem Server …"
                            showSearch -> "${albums.size} Alben, ${songs.size} Titel auf dem Server"
                            view == ServerView.Favorites -> if (state.starred == null) "Lade Favoriten …" else "${songs.size} Favoriten"
                            view == ServerView.Playlists -> if (state.playlists == null) "Lade Playlists …" else "${playlists.size} Playlists"
                            state.loading -> "Lade Alben … (${state.albums.size})"
                            else -> "${state.albums.size} Alben auf dem Server"
                        },
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                        modifier = Modifier.weight(1f),
                    )
                    IconButton(
                        onClick = {
                            when (view) {
                                ServerView.Albums -> library.refresh()
                                ServerView.Favorites -> library.loadStarred()
                                ServerView.Playlists -> library.loadPlaylists()
                            }
                        },
                        enabled = !state.loading,
                    ) { Icon(Icons.Rounded.Refresh, "Neu laden") }
                }
                if (!showSearch) {
                    Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                        ServerView.entries.forEach { v ->
                            FilterChip(selected = view == v, onClick = { view = v }, label = { Text(v.label) })
                        }
                    }
                }
                if (state.loading || state.searching) LinearProgressIndicator(Modifier.fillMaxWidth())
                state.error?.let { Text(it, color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodyMedium) }
            }
        }
        if (songs.isNotEmpty()) {
            items(songs, key = { "s" + it.id }, span = { GridItemSpan(maxLineSpan) }) { s ->
                SongRow(s, playing = s.id.toString() == currentMediaId, onClick = { actions.play(songs, songs.indexOf(s)) })
            }
        }
        if (songs.isNotEmpty() && !showSearch) {
            item(span = { GridItemSpan(maxLineSpan) }) {
                Row(Modifier.padding(horizontal = 8.dp, vertical = 4.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button(onClick = { actions.play(songs, 0, shuffle = true) }) {
                        Icon(Icons.Rounded.Shuffle, null, Modifier.size(18.dp)); Spacer(Modifier.width(6.dp)); Text("Zufällig")
                    }
                    FilledTonalButton(onClick = { actions.play(songs) }) {
                        Icon(Icons.Rounded.PlayArrow, null, Modifier.size(18.dp)); Spacer(Modifier.width(6.dp)); Text("${songs.size} Titel")
                    }
                }
            }
        }
        items(playlists, key = { "p" + it.id }, span = { GridItemSpan(maxLineSpan) }) { p ->
            ListItem(
                headlineContent = { Text(p.name.ifBlank { "Ohne Namen" }, maxLines = 1, overflow = TextOverflow.Ellipsis) },
                supportingContent = {
                    Text(listOf("${p.songCount} Titel", formatDuration(p.durationMs), p.owner).filter { it.isNotBlank() }.joinToString(" · "), maxLines = 1)
                },
                leadingContent = {
                    ArtworkImage(ServerAccess.coverUri(p.coverArt), Modifier.size(48.dp), RoundedCornerShape(10.dp), sizePx = 144)
                },
                modifier = Modifier.clickable { onOpenPlaylist(p) },
            )
        }
        items(albums, key = { "a" + it.id }) { a ->
            Column(Modifier.padding(6.dp).combinedClickable(onClick = { onOpenAlbum(a) })) {
                ArtworkImage(ServerAccess.coverUri(a.coverArt), Modifier.fillMaxWidth().aspectRatio(1f), RoundedCornerShape(18.dp), sizePx = 400)
                Spacer(Modifier.height(6.dp))
                Text(a.name.ifBlank { "Unbekanntes Album" }, maxLines = 1, overflow = TextOverflow.Ellipsis, fontWeight = FontWeight.SemiBold)
                Text(a.artist, maxLines = 1, overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
        }
    }
}

private enum class ServerView(val label: String) { Albums("Alben"), Favorites("Favoriten"), Playlists("Playlists") }

/** Playlist vom Server: Titel werden beim Öffnen geladen. */
@Composable
fun ServerPlaylistScreen(
    library: ServerLibrary,
    playlist: ServerPlaylist,
    currentMediaId: String?,
    actions: LibraryActions,
    onBack: () -> Unit,
    bottomPadding: Dp,
) {
    var songs by remember(playlist.id) { mutableStateOf<List<Song>?>(null) }
    var error by remember(playlist.id) { mutableStateOf<String?>(null) }
    LaunchedEffect(playlist.id) {
        try {
            songs = library.playlistSongs(playlist)
        } catch (e: kotlinx.coroutines.CancellationException) {
            throw e
        } catch (e: Exception) {
            error = ServerLibrary.message(e)
        }
    }
    val list = songs
    if (list == null) {
        Column(Modifier.fillMaxSize().statusBarsPadding().padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            IconButton(onClick = onBack) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, "Zurück") }
            Text(playlist.name, style = MaterialTheme.typography.headlineSmall)
            error?.let { Text(it, color = MaterialTheme.colorScheme.error) } ?: CircularProgressIndicator()
        }
        return
    }
    SongListScreen(
        playlist.name, "Playlist" + if (playlist.owner.isNotBlank()) " von ${playlist.owner}" else "",
        list, ServerAccess.coverUri(playlist.coverArt), numbered = false, currentMediaId, actions, onBack, bottomPadding,
        canEditTags = false,
    )
}

/** Album vom Server: Titel werden beim Öffnen geladen. */
@Composable
fun ServerAlbumScreen(
    library: ServerLibrary,
    album: ServerAlbum,
    currentMediaId: String?,
    actions: LibraryActions,
    onBack: () -> Unit,
    bottomPadding: Dp,
) {
    var songs by remember(album.id) { mutableStateOf<List<Song>?>(null) }
    var error by remember(album.id) { mutableStateOf<String?>(null) }
    LaunchedEffect(album.id) {
        try {
            songs = library.albumSongs(album)
        } catch (e: kotlinx.coroutines.CancellationException) {
            throw e
        } catch (e: Exception) {
            error = ServerLibrary.message(e)
        }
    }
    val list = songs
    if (list == null) {
        Column(Modifier.fillMaxSize().statusBarsPadding().padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            IconButton(onClick = onBack) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, "Zurück") }
            Text(album.name, style = MaterialTheme.typography.headlineSmall)
            error?.let { Text(it, color = MaterialTheme.colorScheme.error) } ?: CircularProgressIndicator()
        }
        return
    }
    SongListScreen(
        album.name,
        listOf(album.artist, album.year.takeIf { it > 0 }?.toString().orEmpty()).filter { it.isNotBlank() }.joinToString(" · "),
        list, ServerAccess.coverUri(album.coverArt), numbered = true, currentMediaId, actions, onBack, bottomPadding,
        canEditTags = false,
    )
}

/** Was der Player für einen Titel vom Server anbietet: Favorit und „Zur Playlist hinzufügen“. */
class ServerTrackUi(val favorite: Boolean, val onToggleFavorite: () -> Unit, val onAddToPlaylist: () -> Unit)

/** Auswahl der Playlist auf dem Server, oder eine neue anlegen. */
@Composable
fun AddToPlaylistDialog(playlists: List<ServerPlaylist>?, onPick: (ServerPlaylist?, String) -> Unit, onDismiss: () -> Unit) {
    var newName by remember { mutableStateOf("") }
    androidx.compose.material3.AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("Zur Playlist hinzufügen") },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState())) {
                when {
                    playlists == null -> CircularProgressIndicator()
                    playlists.isEmpty() -> Text("Noch keine Playlists auf dem Server.", style = MaterialTheme.typography.bodyMedium)
                    else -> playlists.forEach { p ->
                        ListItem(
                            headlineContent = { Text(p.name.ifBlank { "Ohne Namen" }, maxLines = 1, overflow = TextOverflow.Ellipsis) },
                            supportingContent = { Text("${p.songCount} Titel") },
                            modifier = Modifier.clickable { onPick(p, "") },
                        )
                    }
                }
                Spacer(Modifier.height(8.dp))
                OutlinedTextField(newName, { newName = it }, Modifier.fillMaxWidth(), label = { Text("Neue Playlist") }, singleLine = true)
            }
        },
        confirmButton = { TextButton(onClick = { onPick(null, newName) }, enabled = newName.isNotBlank()) { Text("Anlegen") } },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Abbrechen") } },
    )
}
