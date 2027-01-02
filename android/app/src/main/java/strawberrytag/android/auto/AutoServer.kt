package strawberrytag.android.auto

import android.os.SystemClock
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Deferred
import kotlinx.coroutines.async
import kotlinx.coroutines.withTimeoutOrNull
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.server.ServerAlbum
import strawberrytag.android.server.ServerLibrary
import strawberrytag.android.server.ServerPlaylist
import strawberrytag.android.server.ServerTrack
import strawberrytag.android.server.SubsonicClient
import strawberrytag.android.server.SubsonicException

/**
 * Reiter „Server“ mit Favoriten, Playlists und Alben. Geladen wird erst beim Öffnen und nur in den Speicher.
 * Braucht der Server zu lange, steht dort ein Hinweis, und [onLate] meldet den Ordner, sobald die Antwort da ist.
 * Nur auf dem Thread von [scope] benutzen.
 */
class AutoServer(
    private val scope: CoroutineScope,
    /** null, wenn die Anbindung ausgeschaltet ist. */
    private val source: () -> Source?,
    private val onLate: (String) -> Unit,
    private val limit: Int = AutoTree.LIMIT,
    private val timeoutMs: Long = TIMEOUT_MS,
    private val now: () -> Long = SystemClock::elapsedRealtime,
) {
    /** Was der Reiter vom Server braucht. */
    interface Source {
        suspend fun favorites(): List<ServerTrack>
        suspend fun playlists(): List<ServerPlaylist>
        suspend fun playlist(id: String): List<ServerTrack>
        suspend fun albums(): List<ServerAlbum>
        suspend fun album(id: String): List<ServerTrack>
    }

    /** Die Titel einer Liste und der gewählte darin. */
    class Start(val tracks: List<ServerTrack>, val index: Int)

    private class Slot(val result: Deferred<Result<List<Any>>>) {
        var doneAt = 0L
        var failed = false
        val waiting = HashSet<String>()
    }

    private val slots = HashMap<String, Slot>()

    /** Nach einer Änderung an der Anbindung: nichts vom alten Server mehr zeigen. */
    fun clear() = slots.clear()

    /** Inhalt eines Ordners oder ein Hinweis; null, wenn [id] kein Ordner von hier ist. */
    suspend fun children(id: String): List<AutoEntry>? {
        val parts = AutoId.parts(id)
        if (parts.firstOrNull() != AutoId.SERVER) return null
        if (parts.size == 1) return lists
        return try {
            val entries = when (parts[1]) {
                FAVORITES -> load(parts, id) { favorites() }?.let { tracks(parts.take(2), it, parts) }
                PLAYLIST -> load(parts, id) { playlist(parts[2]) }?.let { tracks(parts.take(3), it, parts) }
                ALBUM -> load(parts, id) { album(parts[2]) }?.let { tracks(parts.take(3), it, parts) }
                PLAYLISTS -> load(parts, id) { playlists() }?.let { AutoTree.split(parts, 2, it.map(::playlistEntry), limit) }
                ALBUMS -> load(parts, id) { albums() }?.let { list -> AutoTree.byLetter(parts, list.map { it.name to albumEntry(it) }, limit, grid = true) }
                else -> return null
            }
            (entries ?: return if (slots[keyOf(parts)]?.doneAt == 0L) listOf(note(UiText.Res(R.string.server_auto_slow))) else null)
                .ifEmpty { listOf(note(UiText.Res(R.string.auto_empty))) }
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            listOf(note(ServerLibrary.message(e)))
        }
    }

    /** Der Eintrag selbst, soweit er ohne Anfrage bekannt ist. */
    fun entry(id: String): AutoEntry? {
        val parts = AutoId.parts(id)
        return when {
            parts.firstOrNull() == AutoId.SERVER_PLAY -> AutoEntry(id, UiText.Raw(""), playable = true)
            parts.firstOrNull() != AutoId.SERVER -> null
            parts.size == 1 -> tab
            else -> lists.firstOrNull { it.id == id } ?: AutoEntry(id, tab.title)
        }
    }

    /** Die Titel zu einem Eintrag zum Abspielen; null, wenn es ihn nicht (mehr) gibt. Fehler des Servers werden geworfen. */
    suspend fun start(id: String): Start? {
        val parts = AutoId.parts(id)
        if (parts.size < 4 || parts[0] != AutoId.SERVER_PLAY) return null
        val list = listOf(AutoId.SERVER) + parts.subList(1, parts.size - 2)
        val tracks = when {
            list[1] == FAVORITES && list.size == 2 -> load(list, null) { favorites() }
            list[1] == PLAYLIST && list.size == 3 -> load(list, null) { playlist(list[2]) }
            list[1] == ALBUM && list.size == 3 -> load(list, null) { album(list[2]) }
            else -> return null
        } ?: throw SubsonicException(R.string.server_timeout)
        // Eine Playlist kann denselben Titel mehrfach enthalten und sich seit dem Öffnen geändert haben.
        val track = parts.last()
        val index = parts[parts.size - 2].toIntOrNull()?.takeIf { tracks.getOrNull(it)?.id == track } ?: tracks.indexOfFirst { it.id == track }
        return if (index < 0) null else Start(tracks, index)
    }

    private fun tracks(list: List<String>, tracks: List<ServerTrack>, parts: List<String>): List<AutoEntry>? {
        val entries = tracks.mapIndexed { i, t ->
            AutoEntry(
                AutoId.of(listOf(AutoId.SERVER_PLAY) + list.drop(1) + i.toString() + t.id),
                if (t.title.isBlank()) UiText.Res(R.string.unknown_song) else UiText.Raw(t.title),
                UiText.Raw(t.artist), playable = true, serverCover = t.coverArt.ifEmpty { null },
            )
        }
        return AutoTree.split(parts, list.size, entries, limit)
    }

    private fun albumEntry(a: ServerAlbum) = AutoEntry(
        AutoId.of(AutoId.SERVER, ALBUM, a.id), if (a.name.isBlank()) UiText.Res(R.string.unknown_album) else UiText.Raw(a.name),
        UiText.Raw(a.artist), serverCover = a.coverArt.ifEmpty { null },
    )

    private fun playlistEntry(p: ServerPlaylist) = AutoEntry(
        AutoId.of(AutoId.SERVER, PLAYLIST, p.id), if (p.name.isBlank()) UiText.Res(R.string.unnamed) else UiText.Raw(p.name),
        UiText.Count(R.plurals.songs_count, p.songCount), serverCover = p.coverArt.ifEmpty { null },
    )

    private fun note(text: UiText) = AutoEntry(AutoId.of(AutoId.NOTE, AutoId.SERVER), text, playable = true)

    private fun keyOf(parts: List<String>) = AutoId.of(parts.take(if (parts[1] == PLAYLIST || parts[1] == ALBUM) 3 else 2))

    /** Aus dem Speicher oder vom Server; null, wenn es zu lange dauert. Dann wird [folder] gemeldet, sobald es fertig ist. */
    private suspend fun <T : Any> load(parts: List<String>, folder: String?, request: suspend Source.() -> List<T>): List<T>? {
        val source = source() ?: throw SubsonicException(R.string.server_disabled)
        val key = keyOf(parts)
        val slot = slots[key]?.takeIf { it.doneAt == 0L || now() - it.doneAt < if (it.failed) FAILED_MS else KEEP_MS } ?: request(key, source, request)
        val result = withTimeoutOrNull(timeoutMs) { slot.result.await() }
        if (result == null) {
            folder?.let(slot.waiting::add)
            return null
        }
        @Suppress("UNCHECKED_CAST")
        return result.getOrThrow() as List<T>
    }

    private fun <T : Any> request(key: String, source: Source, request: suspend Source.() -> List<T>): Slot {
        lateinit var slot: Slot
        // Der Abruf läuft auch nach der Zeitgrenze weiter; ein Fehler bleibt kurz stehen, sonst fragte das Auto endlos nach.
        slot = Slot(scope.async(start = CoroutineStart.LAZY) {
            val result = try {
                Result.success(source.request())
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                Result.failure(e)
            }
            slot.failed = result.isFailure
            slot.doneAt = now().coerceAtLeast(1)
            if (slots[key] === slot) slot.waiting.forEach(onLate)
            result
        })
        slots[key] = slot
        slot.result.start()
        return slot
    }

    companion object {
        /** Unter den 10 Sekunden, die Android Auto höchstens warten soll. */
        private const val TIMEOUT_MS = 8_000L
        private const val KEEP_MS = 5 * 60_000L
        private const val FAILED_MS = 10_000L

        private const val FAVORITES = "favorites"
        private const val PLAYLISTS = "playlists"
        private const val PLAYLIST = "playlist"
        private const val ALBUMS = "albums"
        private const val ALBUM = "album"

        val tab = AutoEntry(AutoId.SERVER, UiText.Res(R.string.server_auto_tab), icon = R.drawable.auto_server)

        private val lists = listOf(
            AutoEntry(AutoId.of(AutoId.SERVER, FAVORITES), UiText.Res(R.string.server_favorites)),
            AutoEntry(AutoId.of(AutoId.SERVER, PLAYLISTS), UiText.Res(R.string.server_playlists)),
            AutoEntry(AutoId.of(AutoId.SERVER, ALBUMS), UiText.Res(R.string.tab_albums), grid = true),
        )

        /** Android Auto zeigt höchstens vier Reiter: Gibt es Radio und Server, teilen sie sich den letzten. */
        fun tabs(radio: Boolean, server: Boolean): List<AutoEntry> = AutoTree.tabs + when {
            radio && server -> listOf(tab.copy(title = UiText.Res(R.string.server_auto_streaming)))
            server -> listOf(tab)
            radio -> listOf(AutoRadio.tab)
            else -> emptyList()
        }

        fun isOwn(id: String): Boolean = AutoId.parts(id).firstOrNull().let { it == AutoId.SERVER || it == AutoId.SERVER_PLAY }

        fun source(client: SubsonicClient): Source = object : Source {
            override suspend fun favorites() = client.starred()
            override suspend fun playlists() = client.playlists().sortedWith(compareBy(String.CASE_INSENSITIVE_ORDER) { it.name })
            override suspend fun playlist(id: String) = client.playlist(id)
            override suspend fun albums() = client.allAlbums()
            override suspend fun album(id: String) = client.album(id)
        }
    }
}
