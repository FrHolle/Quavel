package strawberrytag.android.ui

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.data.Album
import strawberrytag.android.data.Group
import strawberrytag.android.data.LibrarySnapshot
import strawberrytag.android.server.ServerAlbum
import strawberrytag.android.server.ServerPlaylist

class PagesTest {
    private val album = Album(42, "Das Album", "Band", 1999, emptyList())
    private val artist = Group("AC/DC", emptyList())
    private val genre = Group("AC/DC", emptyList())
    private val folder = Group("Music/Band/Das Album", emptyList())
    private val library = LibrarySnapshot(albums = listOf(album), artists = listOf(artist), genres = listOf(genre), folders = listOf(folder), loaded = true)
    private val loading = LibrarySnapshot()
    private val libraryPages = listOf(
        Page.AlbumPage(album), Page.GroupPage(GroupKind.Artist, artist), Page.GroupPage(GroupKind.Genre, genre), Page.GroupPage(GroupKind.Folder, folder),
    )
    private val serverPages = listOf(
        Page.ServerAlbumPage(ServerAlbum("al-1", "Album", "Band", 2001, "co-1", 12)),
        Page.ServerPlaylistPage(ServerPlaylist("pl-1", "Liste", 3, 3_000_000_000L, "", "ich", readOnly = true)),
    )

    @Test fun pagesSurviveSavingAndRestoring() {
        (libraryPages + serverPages).forEach { assertEquals(it, restorePage(it.key, library, serverEnabled = true)) }
    }

    @Test fun keysAreSmallAndDistinct() {
        val keys = (libraryPages + serverPages).map { it.key }
        assertEquals(keys.size, keys.distinct().size)
        assertTrue(keys.all { key -> key.sumOf { it.length } < 100 })
    }

    @Test fun waitsForTheLibrary() {
        libraryPages.forEach { page ->
            val pending = restorePage(page.key, loading, serverEnabled = false)
            assertEquals(Page.Pending(page.key), pending)
            // Gleicher Schlüssel, damit die Oberfläche beim Auflösen nicht neu überblendet.
            assertEquals(page.key, pending!!.key)
        }
        val waiting = resolvePages(libraryPages.map { Page.Pending(it.key) }, loading, serverEnabled = false)
        assertEquals(libraryPages, resolvePages(waiting, library, serverEnabled = false))
    }

    @Test fun missingTargetsDisappear() {
        val empty = LibrarySnapshot(loaded = true)
        libraryPages.forEach { assertNull(restorePage(it.key, empty, serverEnabled = true)) }
        assertNull(restorePage(Page.GroupPage(GroupKind.Check, Group("no_album", emptyList())).key, empty, serverEnabled = true))
        serverPages.forEach { assertNull(restorePage(it.key, library, serverEnabled = false)) }
        assertEquals(emptyList<Page>(), resolvePages(listOf(Page.Pending(libraryPages[0].key)), empty, serverEnabled = true))
    }

    @Test fun openPagesStayAsTheyAre() {
        // Nach dem Bearbeiten kann ein Album eine neue ID haben; die offene Seite bleibt trotzdem.
        assertEquals(libraryPages, resolvePages(libraryPages, LibrarySnapshot(loaded = true), serverEnabled = false))
    }

    @Test fun brokenKeysAreIgnored() {
        listOf(emptyList(), listOf("?"), listOf("group"), listOf("group", "Other", "x"), listOf("album"), listOf("album", "x")).forEach {
            assertNull(restorePage(it, library, serverEnabled = true))
        }
    }

    @Test fun titles() {
        assertEquals(UiText.Raw("Das Album"), groupTitle(GroupKind.Folder, folder))
        assertEquals(UiText.Raw("AC/DC"), groupTitle(GroupKind.Artist, artist))
        assertEquals(UiText.Res(R.string.no_genre), groupTitle(GroupKind.Genre, Group("", emptyList())))
        assertEquals(UiText.Res(R.string.check_no_album), groupTitle(GroupKind.Check, Group("no_album", emptyList())))
    }

    @Test fun subtitles() {
        assertEquals("Music/Band", groupSubtitle(GroupKind.Folder, folder))
        assertEquals("", groupSubtitle(GroupKind.Folder, Group("Music", emptyList())))
        assertEquals("", groupSubtitle(GroupKind.Artist, artist))
        assertEquals("", groupSubtitle(GroupKind.Genre, genre))
    }

    @Test fun closingTwiceClosesOnePage() {
        val stack = mutableListOf(libraryPages[0], libraryPages[1])
        stack.close(libraryPages[1])
        stack.close(libraryPages[1])
        assertEquals(listOf(libraryPages[0]), stack)
        stack.close(libraryPages[0])
        stack.close(libraryPages[0])
        assertEquals(emptyList<Page>(), stack)
    }

    /** Titel ohne Genre stehen in einer Gruppe mit leerem Namen; auch ihre Seite kommt wieder. */
    @Test fun songsWithoutGenreAreRestored() {
        val page = Page.GroupPage(GroupKind.Genre, Group("", emptyList()))
        assertEquals(page, restorePage(page.key, library.copy(genres = listOf(genre, page.group)), serverEnabled = false))
    }
}
