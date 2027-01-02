package strawberrytag.android.ui

import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.saveable.Saver
import androidx.compose.runtime.saveable.listSaver
import androidx.compose.runtime.snapshots.SnapshotStateList
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.data.Album
import strawberrytag.android.data.Group
import strawberrytag.android.data.LibrarySnapshot
import strawberrytag.android.data.Song
import strawberrytag.android.data.sortedInFolder
import strawberrytag.android.server.ServerAlbum
import strawberrytag.android.server.ServerPlaylist

/** Woher eine Gruppe stammt; der Name steht im gespeicherten Schlüssel. */
enum class GroupKind { Artist, Genre, Folder, Check }

/** Beschriftung einer Gruppe. Ihr Name ist nur eine Kennung: leer für Titel ohne Genre, bei der Werkstatt die ID der Prüfung. */
fun groupTitle(kind: GroupKind, group: Group): UiText = when (kind) {
    GroupKind.Artist -> UiText.Raw(group.name)
    GroupKind.Genre -> if (group.name.isBlank()) UiText.Res(R.string.no_genre) else UiText.Raw(group.name)
    GroupKind.Folder -> UiText.Raw(group.name.substringAfterLast('/'))
    GroupKind.Check -> checkTitle(group.name)?.let { UiText.Res(it) } ?: UiText.Raw(group.name)
}

/** Unter dem Titel einer Gruppe: bei Ordnern der Pfad darüber. Andere Namen können auch Schrägstriche haben, z. B. „AC/DC“. */
fun groupSubtitle(kind: GroupKind, group: Group): String = if (kind == GroupKind.Folder) group.name.substringBeforeLast('/', "") else ""

/** „Zurück“ auf einer Seite. Beim Überblenden ist sie noch antippbar, ein zweiter Tipp soll nicht die Seite darunter schließen. */
fun MutableList<Page>.close(page: Page) {
    if (lastOrNull()?.key == page.key) removeAt(lastIndex)
}

private const val KEY_ALBUM = "album"
private const val KEY_GROUP = "group"
private const val KEY_PLAYLIST = "playlist"
private const val KEY_SERVER_ALBUM = "server_album"
private const val KEY_SERVER_PLAYLIST = "server_playlist"

/**
 * Seite über der Bibliothek. Gespeichert wird beim Neuaufbau der Oberfläche (z. B. beim Drehen) nur der kleine [key],
 * keine Titelliste, denn Android begrenzt die Größe des gespeicherten Zustands.
 */
sealed interface Page {
    val key: List<String>

    data class AlbumPage(val album: Album) : Page {
        override val key get() = arrayListOf(KEY_ALBUM, album.id.toString())
    }

    data class GroupPage(val kind: GroupKind, val group: Group) : Page {
        override val key get() = arrayListOf(KEY_GROUP, kind.name, group.name)
    }

    data class PlaylistPage(val id: String) : Page {
        override val key get() = arrayListOf(KEY_PLAYLIST, id)
    }

    data class ServerAlbumPage(val album: ServerAlbum) : Page {
        override val key get() = album.run { arrayListOf(KEY_SERVER_ALBUM, id, name, artist, year.toString(), coverArt, songCount.toString()) }
    }

    data class ServerPlaylistPage(val playlist: ServerPlaylist) : Page {
        override val key get() = playlist.run { arrayListOf(KEY_SERVER_PLAYLIST, id, name, songCount.toString(), durationMs.toString(), coverArt, owner, if (readOnly) "1" else "") }
    }

    /** Gespeicherte Seite, deren Inhalt erst feststeht, wenn die Bibliothek geladen ist. */
    data class Pending(override val key: List<String>) : Page
}

/** Seite zu einem gespeicherten Schlüssel; [Page.Pending], solange die Bibliothek lädt, null, wenn es das Ziel nicht mehr gibt. */
fun restorePage(key: List<String>, library: LibrarySnapshot, serverEnabled: Boolean): Page? {
    fun text(i: Int) = key.getOrNull(i).orEmpty()
    fun number(i: Int) = text(i).toLongOrNull() ?: 0
    return when (text(0)) {
        KEY_SERVER_ALBUM ->
            if (serverEnabled) Page.ServerAlbumPage(ServerAlbum(text(1), text(2), text(3), number(4).toInt(), text(5), number(6).toInt())) else null
        KEY_SERVER_PLAYLIST ->
            if (serverEnabled) Page.ServerPlaylistPage(ServerPlaylist(text(1), text(2), number(3).toInt(), number(4), text(5), text(6), text(7) == "1")) else null
        KEY_PLAYLIST -> Page.PlaylistPage(text(1))
        KEY_ALBUM -> {
            if (!library.loaded) return Page.Pending(key)
            library.albums.firstOrNull { it.id.toString() == text(1) }?.let(Page::AlbumPage)
        }
        KEY_GROUP -> {
            if (!library.loaded) return Page.Pending(key)
            val kind = GroupKind.entries.firstOrNull { it.name == text(1) } ?: return null
            val group = when (kind) {
                GroupKind.Artist -> library.artists.firstOrNull { it.name == text(2) }
                GroupKind.Genre -> library.genres.firstOrNull { it.name == text(2) }
                GroupKind.Folder -> library.folders.firstOrNull { it.name == text(2) }
                GroupKind.Check -> workshopGroup(text(2), library.songs)
            }
            group?.let { Page.GroupPage(kind, it) }
        }
        else -> null
    }
}

/** Die Titel einer geöffneten Gruppe auf dem Stand der Bibliothek, Ordner in ihrer Reihenfolge, sonst nach Titel. */
fun groupSongs(kind: GroupKind, group: Group, library: LibrarySnapshot): List<Song> {
    val ids = group.songs.map { it.id }.toSet()
    val songs = library.songs.filter { it.id in ids }.ifEmpty { group.songs }
    return if (kind == GroupKind.Folder) sortedInFolder(songs) else songs
}

/** Löst wartende Seiten auf und lässt verschwundene weg; offene Seiten bleiben, wie sie sind. */
fun resolvePages(pages: List<Page>, library: LibrarySnapshot, serverEnabled: Boolean): List<Page> =
    pages.mapNotNull { if (it is Page.Pending) restorePage(it.key, library, serverEnabled) else it }

/** Speichert vom Seitenstapel nur die Schlüssel. Ist die Bibliothek beim Wiederherstellen noch da, stehen die Seiten sofort wieder. */
fun pageStackSaver(library: () -> LibrarySnapshot, serverEnabled: () -> Boolean): Saver<SnapshotStateList<Page>, Any> = listSaver(
    save = { stack -> stack.map { ArrayList(it.key) } },
    restore = { keys -> mutableStateListOf<Page>().apply { addAll(resolvePages(keys.map(Page::Pending), library(), serverEnabled())) } },
)
