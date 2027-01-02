package strawberrytag.android.auto

import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.yield
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.server.ServerAlbum
import strawberrytag.android.server.ServerPlaylist
import strawberrytag.android.server.ServerTrack
import strawberrytag.android.server.SubsonicException

class AutoServerTest {
    private fun track(id: String) = ServerTrack(id, "Titel $id", "Anna", "Album", "al", "", "", 1, 1, 2020, 1000, "co-$id", "mp3", "audio/mpeg", 128)
    private fun album(id: String, name: String) = ServerAlbum(id, name, "Anna", 2020, "", 2)

    private class Fake(
        val tracks: List<ServerTrack> = emptyList(), val albums: List<ServerAlbum> = emptyList(), val lists: List<ServerPlaylist> = emptyList(),
    ) : AutoServer.Source {
        var asked = 0
        var wait: CompletableDeferred<Unit>? = null
        var error: Exception? = null
        private suspend fun <T> answer(value: T): T { asked++; wait?.await(); error?.let { throw it }; return value }
        override suspend fun favorites() = answer(tracks)
        override suspend fun playlists() = answer(lists)
        override suspend fun playlist(id: String) = answer(tracks)
        override suspend fun albums() = answer(albums)
        override suspend fun album(id: String) = answer(tracks)
    }

    private val late = mutableListOf<String>()
    private var clock = 1L

    private fun CoroutineScope.server(source: AutoServer.Source?, limit: Int = 200) = AutoServer(this, { source }, late::add, limit, timeoutMs = 50) { clock }

    private val favorites = AutoId.of(AutoId.SERVER, "favorites")
    private val albums = AutoId.of(AutoId.SERVER, "albums")

    @Test fun neverMoreThanFourTabs() {
        assertEquals(AutoTree.tabs, AutoServer.tabs(radio = false, server = false))
        assertEquals(AutoId.SERVER, AutoServer.tabs(radio = false, server = true).last().id)
        val both = AutoServer.tabs(radio = true, server = true)
        assertEquals(4, both.size)
        assertEquals(AutoId.SERVER to UiText.Res(R.string.server_auto_streaming), both.last().id to both.last().title)
    }

    @Test fun nothingIsAskedBeforeAFolderIsOpened() = runBlocking {
        val fake = Fake()
        val server = server(fake)
        assertEquals(3, server.children(AutoId.SERVER)!!.size)
        assertNotNull(server.entry(AutoId.SERVER))
        assertEquals(0, fake.asked)
        assertNull(server.children(AutoId.MUSIC))
    }

    @Test fun aTrackStartsItsListAtTheRightPlace() = runBlocking {
        // Derselbe Titel zweimal: Gewählt ist der zweite.
        val fake = Fake(tracks = listOf(track("a/1"), track("b"), track("a/1")))
        val server = server(fake)
        val entries = server.children(AutoId.of(AutoId.SERVER, "playlist", "p/1"))!!
        assertTrue(entries.all { it.playable && it.serverCover != null })
        val start = server.start(entries[2].id)!!
        assertEquals(2, start.index)
        assertEquals(3, start.tracks.size)
        assertEquals("aus dem Speicher", 1, fake.asked)
        assertNull(server.start(AutoId.of(AutoId.SERVER_PLAY, "playlist", "p/1", "0", "weg")))
        assertNull(server.start(AutoId.of(AutoId.SERVER_PLAY, "favorites")))
        // Die Liste hat sich geändert: Der Titel zählt, nicht die alte Stelle.
        assertEquals(1, server.start(AutoId.of(AutoId.SERVER_PLAY, "playlist", "p/1", "0", "b"))!!.index)
    }

    @Test fun longListsAreComplete() = runBlocking {
        val fake = Fake(tracks = List(25) { track("$it") }, albums = List(15) { album("x$it", "Alpha $it") } + List(4) { album("y$it", "Ähre $it") } + album("z", "Zug") + album("1", "1984"))
        val server = server(fake, limit = 10)
        val parts = server.children(favorites)!!
        assertEquals(3, parts.size)
        assertEquals((0 until 25).map { "Titel $it" }, parts.flatMap { server.children(it.id)!! }.map { (it.title as UiText.Raw).value })
        val letters = server.children(albums)!!
        assertEquals(listOf("#", "A", "Z"), letters.map { (it.title as UiText.Raw).value })
        assertEquals(19, server.children(letters[1].id)!!.flatMap { server.children(it.id)!! }.size)
        assertEquals(2, fake.asked)
    }

    @Test fun aSlowServerGivesANoteAndReportsLater() = runBlocking {
        val fake = Fake(tracks = listOf(track("1"))).apply { wait = CompletableDeferred() }
        val server = server(fake)
        assertEquals(UiText.Res(R.string.server_auto_slow), server.children(favorites)!!.single().title)
        assertEquals(emptyList<String>(), late)
        fake.wait!!.complete(Unit)
        while (late.isEmpty()) yield()
        assertEquals(listOf(favorites), late)
        assertEquals(UiText.Raw("Titel 1"), server.children(favorites)!!.single().title)
        assertEquals(1, fake.asked)
    }

    @Test fun errorsAreShownAndTriedAgainLater() = runBlocking {
        val fake = Fake(tracks = listOf(track("1"))).apply { error = java.net.UnknownHostException("musik.example.org") }
        val server = server(fake)
        repeat(2) { assertEquals(UiText.Res(R.string.server_not_found), server.children(favorites)!!.single().title) }
        assertEquals("kurz gemerkt", 1, fake.asked)
        fake.error = null
        clock += 11_000
        assertEquals(UiText.Raw("Titel 1"), server.children(favorites)!!.single().title)
        clock += 6 * 60_000
        server.children(favorites)
        assertEquals("nach fünf Minuten neu", 3, fake.asked)
        server.clear()
        server.children(favorites)
        assertEquals(4, fake.asked)
    }

    @Test fun withoutAServerThereIsAMessage() = runBlocking {
        val server = server(null)
        assertEquals(UiText.Res(R.string.server_disabled), server.children(favorites)!!.single().title)
        val failure = runCatching { server.start(AutoId.of(AutoId.SERVER_PLAY, "favorites", "0", "1")) }.exceptionOrNull()
        assertEquals(UiText.Res(R.string.server_disabled), (failure as SubsonicException).text)
    }

    @Test fun onlyServerPathsAreServerCovers() {
        assertEquals("al-1", CoverProvider.serverId(listOf("server", "al-1")))
        assertNull(CoverProvider.serverId(listOf("server", "al-1", "x")))
        assertNull(CoverProvider.serverId(listOf("station", "al-1")))
    }
}
