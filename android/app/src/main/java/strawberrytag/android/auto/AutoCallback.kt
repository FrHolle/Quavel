package strawberrytag.android.auto

import android.content.ContentResolver
import android.content.Context
import android.net.Uri
import android.os.Bundle
import android.provider.MediaStore
import android.util.Log
import androidx.annotation.OptIn
import androidx.media3.common.C
import androidx.media3.common.MediaItem
import androidx.media3.common.MediaMetadata
import androidx.media3.common.Player
import androidx.media3.common.util.UnstableApi
import androidx.media3.session.LibraryResult
import androidx.media3.session.MediaConstants
import androidx.media3.session.MediaLibraryService.LibraryParams
import androidx.media3.session.MediaLibraryService.MediaLibrarySession
import androidx.media3.session.MediaSession
import androidx.media3.session.MediaSession.ControllerInfo
import androidx.media3.session.SessionCommand
import androidx.media3.session.SessionError
import androidx.media3.session.SessionResult
import com.google.common.collect.ImmutableList
import com.google.common.util.concurrent.Futures
import com.google.common.util.concurrent.ListenableFuture
import java.util.concurrent.ConcurrentHashMap
import kotlin.random.Random
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.drop
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.guava.future
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.data.AppLibrary
import strawberrytag.android.data.LibrarySnapshot
import strawberrytag.android.data.PlaylistMatcher
import strawberrytag.android.data.PlaylistStore
import strawberrytag.android.data.Song
import strawberrytag.android.playback.ForeignControllers
import strawberrytag.android.playback.PlaybackService
import strawberrytag.android.playback.toMediaItem
import strawberrytag.android.radio.OwnStation
import strawberrytag.android.radio.RadioException
import strawberrytag.android.radio.RadioStation
import strawberrytag.android.radio.RadioStore
import strawberrytag.android.resume.AppResume
import strawberrytag.android.resume.AppWorks
import strawberrytag.android.resume.SpokenWork
import strawberrytag.android.resume.WorkResolver
import strawberrytag.android.resume.toWorkInput
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.server.ServerLibrary

/** Menü und Titelstart für Android Auto; wer es lesen darf, entscheidet [ForeignControllers]. */
@OptIn(UnstableApi::class)
class AutoCallback(private val context: Context, private val scope: CoroutineScope) : MediaLibrarySession.Callback {
    private val radio = RadioStore.get(context)

    private suspend fun favorites(): List<RadioStation> = radio.awaitRead().favorites

    private val server = AutoServer(scope, { ServerAccess.client()?.let(AutoServer::source) }, { folder -> session?.notifyChildrenChanged(folder, Int.MAX_VALUE, null) })
    private var session: MediaLibrarySession? = null

    private class Works(val snapshot: LibrarySnapshot, val resolver: WorkResolver, val list: List<SpokenWork<Song>>) {
        val matcher = PlaylistMatcher(snapshot.songs)
    }

    /** Die Hörwerke zum letzten Stand der Bibliothek, das Erkennen dauert bei großen Sammlungen. */
    @Volatile private var works: Works? = null

    /** Geöffnete Ordner, die bei einer Änderung neu gelesen werden sollen. */
    private val opened = ConcurrentHashMap.newKeySet<String>()

    override fun onConnect(session: MediaSession, controller: ControllerInfo): MediaSession.ConnectionResult {
        if (ForeignControllers.isAndroidAuto(context, controller)) {
            runCatching { CoverProvider.allow(context) }.onFailure { Log.w(TAG, "Cover nicht freigegeben", it) }
        }
        return ForeignControllers.connect(context, session, controller)
    }

    /**
     * Die Antwort muss sofort fertig sein, keine Coroutine: Media3 blockiert bei Verbindungen über den `MediaBrowser` von Android
     * (Android Auto, Systemoberfläche) den Hauptthread, bis sie da ist. Käme sie erst über den Hauptthread, hinge die App für immer.
     */
    override fun onGetLibraryRoot(session: MediaLibrarySession, browser: ControllerInfo, params: LibraryParams?): ListenableFuture<LibraryResult<MediaItem>> =
        Futures.immediateFuture(
            // Die Karte „Zuletzt gehört“ des Systems gibt es nicht; mit dem Menü könnte sie nichts anfangen.
            if (params?.isRecent == true) LibraryResult.ofError(SessionError.ERROR_NOT_SUPPORTED)
            else LibraryResult.ofItem(folder(AutoEntry(AutoId.ROOT, UiText.Raw("Quavel"))), null),
        )

    override fun onGetItem(session: MediaLibrarySession, browser: ControllerInfo, mediaId: String): ListenableFuture<LibraryResult<MediaItem>> =
        scope.future {
            // Die oberen Ebenen gibt es immer, auch solange die Bibliothek lädt oder die Berechtigung fehlt.
            val entry = if (mediaId == AutoId.ROOT) AutoEntry(AutoId.ROOT, UiText.Raw("Quavel"))
            else (AutoTree.tabs + AutoRadio.tab).firstOrNull { it.id == mediaId } ?: server.entry(mediaId) ?: AutoRadio.find(favorites(), mediaId)?.let(AutoRadio::entry) ?: tree()?.let { tree -> withContext(Dispatchers.Default) { tree.entry(mediaId) } }
            entry?.let { LibraryResult.ofItem(it.toItem(), null) } ?: LibraryResult.ofError(SessionError.ERROR_BAD_VALUE)
        }

    override fun onGetChildren(
        session: MediaLibrarySession, browser: ControllerInfo, parentId: String, page: Int, pageSize: Int, params: LibraryParams?,
    ): ListenableFuture<LibraryResult<ImmutableList<MediaItem>>> = scope.future {
        val entries = entriesOf(parentId) ?: return@future LibraryResult.ofError(SessionError.ERROR_BAD_VALUE)
        if (parentId != AutoId.ROOT) opened += parentId
        val shown = entries.drop((page.toLong() * pageSize).coerceIn(0, Int.MAX_VALUE.toLong()).toInt()).take(pageSize)
        LibraryResult.ofItemList(shown.map { it.toItem() }, null)
    }

    private suspend fun entriesOf(parentId: String): List<AutoEntry>? {
        if (parentId == AutoId.ROOT) return AutoServer.tabs(radio = favorites().isNotEmpty(), server = ServerAccess.enabled)
        // Ebenso ohne Berechtigung: Titel vom Server liegen nicht auf dem Gerät.
        if (AutoServer.isOwn(parentId)) {
            val entries = server.children(parentId)
            return if (parentId == AutoId.SERVER && favorites().isNotEmpty()) listOf(AutoRadio.tab) + entries.orEmpty() else entries
        }
        // Vor der Prüfung der Berechtigung: Sender brauchen keinen Zugriff auf die Musik.
        if (parentId == AutoId.RADIO) return AutoRadio.entries(favorites()).ifEmpty { listOf(note(R.string.auto_empty)) }
        if (!AppLibrary.canRead(context)) return listOf(note(R.string.auto_permission))
        // Dauert das Einlesen länger, meldet watch() danach die Änderung.
        val tree = tree() ?: return listOf(note(R.string.auto_loading))
        val entries = withContext(Dispatchers.Default) { tree.children(parentId) }
        return if (entries?.isEmpty() == true) listOf(note(R.string.auto_empty)) else entries
    }

    private fun note(text: Int) = AutoEntry(AutoId.of(AutoId.NOTE, context.resources.getResourceEntryName(text)), UiText.Res(text), playable = true)

    /** Aus dem Auto kommt nur eine Kennung; die App schickt fertige Titel mit Adresse, die unverändert bleiben. */
    override fun onSetMediaItems(
        mediaSession: MediaSession, controller: ControllerInfo, mediaItems: MutableList<MediaItem>, startIndex: Int, startPositionMs: Long,
    ): ListenableFuture<MediaSession.MediaItemsWithStartPosition> {
        val item = mediaItems.singleOrNull()?.takeIf { it.localConfiguration == null }
        val query = item?.requestMetadata?.searchQuery
        if (item == null || (item.mediaId.isEmpty() && query == null)) return super.onSetMediaItems(mediaSession, controller, mediaItems, startIndex, startPositionMs)
        return scope.future {
            if (query != null && query.isBlank()) resumeQueue(mediaSession.player)?.let { return@future it }
            if (query == null && AutoServer.isOwn(item.mediaId)) return@future serverSongs(mediaSession, controller, item.mediaId)
            val stations = favorites()
            val hits = if (query.isNullOrBlank()) emptyList() else AutoRadio.search(stations, query.take(MAX_QUERY))
            (if (query == null) AutoRadio.find(stations, item.mediaId) else hits.firstOrNull { it.second == AutoRadio.EXACT }?.first)?.let { return@future station(mediaSession, it) }
            val start = tree()?.let { tree ->
                withContext(Dispatchers.Default) {
                    when {
                        query == null -> tree.start(item.mediaId)
                        // „Spiel Musik“ ohne Namen, und es gibt nichts fortzusetzen.
                        query.isBlank() -> tree.start(AutoId.SHUFFLE)
                        else -> search(tree, query, item.requestMetadata.extras)
                    }
                }
            }
            if (start == null) {
                hits.firstOrNull()?.let { return@future station(mediaSession, it.first) }
                // Media3 verwirft einen misslungenen Start ohne Meldung.
                val message = if (!AppLibrary.canRead(context)) R.string.auto_permission else if (query != null) R.string.auto_empty else R.string.auto_not_found
                mediaSession.sendError(SessionError(SessionError.ERROR_BAD_VALUE, context.getString(message)))
                if (ForeignControllers.isOwn(controller)) PlaybackService.report(UiText.Res(message))
                Log.w(TAG, "Eintrag nicht gefunden")
                throw IllegalArgumentException("unknown item")
            }
            val items = withContext(Dispatchers.Default) { start.songs.map { it.toMediaItem() } }
            // Wie beim Start aus der App: der Reihe nach, außer es ist „Alles zufällig“.
            mediaSession.player.shuffleModeEnabled = start.shuffle
            if (start.chosen) AppResume.choosePosition()
            val index = if (start.shuffle) Random.nextInt(items.size) else start.index
            MediaSession.MediaItemsWithStartPosition(items, index, if (start.positionMs > 0) start.positionMs else C.TIME_UNSET)
        }
    }

    private suspend fun serverSongs(session: MediaSession, controller: ControllerInfo, id: String): MediaSession.MediaItemsWithStartPosition {
        val message = try {
            server.start(id)?.let { start ->
                val items = withContext(Dispatchers.Default) { start.tracks.map { ServerAccess.toSong(it).toMediaItem() } }
                session.player.shuffleModeEnabled = false
                return MediaSession.MediaItemsWithStartPosition(items, start.index, C.TIME_UNSET)
            }
            UiText.Res(R.string.server_not_available)
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            ServerLibrary.message(e)
        }
        session.sendError(SessionError(SessionError.ERROR_IO, message.resolve(context.resources)))
        if (ForeignControllers.isOwn(controller)) PlaybackService.report(message)
        throw IllegalArgumentException("server item not available")
    }

    private suspend fun station(session: MediaSession, station: RadioStation): MediaSession.MediaItemsWithStartPosition {
        val playable = try {
            OwnStation.playable(station)
        } catch (e: RadioException) {
            session.sendError(SessionError(SessionError.ERROR_IO, context.getString(R.string.radio_error_unreachable)))
            throw e
        }
        session.player.shuffleModeEnabled = false
        return MediaSession.MediaItemsWithStartPosition(listOf(playable.toMediaItem()), 0, C.TIME_UNSET)
    }

    /** Die Warteschlange an ihrer Stelle; null, wenn sie leer ist. */
    private fun resumeQueue(player: Player): MediaSession.MediaItemsWithStartPosition? {
        if (player.mediaItemCount == 0) return null
        AppResume.choosePosition()
        val items = (0 until player.mediaItemCount).map(player::getMediaItemAt)
        return MediaSession.MediaItemsWithStartPosition(items, player.currentMediaItemIndex, if (player.playbackState == Player.STATE_ENDED) 0 else player.currentPosition)
    }

    /** Nennt der Sprachbefehl eine Art, etwa „das Album …“, geht sie vor. */
    private fun search(tree: AutoTree, query: String, extras: Bundle?): AutoStart? {
        val kind = when (extras?.getString(MediaStore.EXTRA_MEDIA_FOCUS)) {
            MediaStore.Audio.Artists.ENTRY_CONTENT_TYPE -> AutoSearch.Kind.Artist
            MediaStore.Audio.Albums.ENTRY_CONTENT_TYPE -> AutoSearch.Kind.Album
            MediaStore.Audio.Genres.ENTRY_CONTENT_TYPE -> AutoSearch.Kind.Genre
            else -> null
        }
        return AutoSearch(tree).start(query.take(MAX_QUERY), kind)
    }

    override fun onSearch(session: MediaLibrarySession, browser: ControllerInfo, query: String, params: LibraryParams?): ListenableFuture<LibraryResult<Void>> =
        scope.future {
            session.notifySearchResultChanged(browser, query, searchEntries(query).size, params)
            LibraryResult.ofVoid()
        }

    override fun onGetSearchResult(
        session: MediaLibrarySession, browser: ControllerInfo, query: String, page: Int, pageSize: Int, params: LibraryParams?,
    ): ListenableFuture<LibraryResult<ImmutableList<MediaItem>>> = scope.future {
        val shown = searchEntries(query).drop((page.toLong() * pageSize).coerceIn(0, Int.MAX_VALUE.toLong()).toInt()).take(pageSize)
        LibraryResult.ofItemList(shown.map { it.toItem() }, null)
    }

    private suspend fun searchEntries(query: String): List<AutoEntry> =
        AutoRadio.search(favorites(), query.take(MAX_QUERY)).take(MAX_STATIONS).map { AutoRadio.entry(it.first).copy(group = UiText.Res(R.string.radio_title)) } + tree()?.let { tree -> withContext(Dispatchers.Default) { AutoSearch(tree).entries(query.take(MAX_QUERY)) } }.orEmpty()

    /** Von [PlaybackService] gesetzt, sobald die Sitzung steht. */
    var buttons: AutoButtons? = null

    override fun onCustomCommand(session: MediaSession, controller: ControllerInfo, customCommand: SessionCommand, args: Bundle): ListenableFuture<SessionResult> =
        Futures.immediateFuture(SessionResult(if (buttons?.run(customCommand.customAction) == true) SessionResult.RESULT_SUCCESS else SessionError.ERROR_NOT_SUPPORTED))

    /** Fertige Titel mit Adresse nimmt der Dienst nur von der App selbst; alle anderen wählen aus dem Menü. */
    override fun onAddMediaItems(
        mediaSession: MediaSession, controller: ControllerInfo, mediaItems: MutableList<MediaItem>,
    ): ListenableFuture<MutableList<MediaItem>> =
        if (ForeignControllers.isOwn(controller)) super.onAddMediaItems(mediaSession, controller, mediaItems)
        else Futures.immediateFailedFuture(UnsupportedOperationException())

    /** Meldet offenen Ordnern Änderungen an der Bibliothek und an den angefangenen Hörwerken, aber nicht jede neue Hörposition. */
    fun watch(session: MediaLibrarySession) {
        this.session = session
        scope.launch {
            ServerAccess.changes.drop(1).collectLatest {
                server.clear()
                delay(CHANGE_DELAY_MS)
                (opened.filter(AutoServer::isOwn) + AutoId.ROOT).forEach { session.notifyChildrenChanged(it, Int.MAX_VALUE, null) }
            }
        }
        val open = AppResume.store(context).visible.map { records -> records.map { it.work to it.track } }.distinctUntilChanged()
        scope.launch {
            radio.stations.map { it.favorites }.distinctUntilChanged().collectLatest {
                delay(CHANGE_DELAY_MS)
                // Mit dem ersten Favoriten kommt der Reiter dazu, mit dem letzten verschwindet er.
                listOf(AutoId.ROOT, AutoId.RADIO, AutoId.SERVER).forEach { session.notifyChildrenChanged(it, Int.MAX_VALUE, null) }
            }
        }
        scope.launch {
            combine(AppLibrary.snapshot, AppWorks.resolver, open, PlaylistStore.get(context).lists) { state -> state.toList() }.collectLatest {
                delay(CHANGE_DELAY_MS)
                opened.toList().forEach { session.notifyChildrenChanged(it, Int.MAX_VALUE, null) }
            }
        }
    }

    /** null ohne Berechtigung oder wenn das Einlesen zu lange dauert. */
    private suspend fun tree(): AutoTree? {
        if (!AppLibrary.canRead(context)) return null
        AppLibrary.ensureLoaded(context)
        val snapshot = withTimeoutOrNull(LOAD_TIMEOUT_MS) { AppLibrary.snapshot.first { it.loaded } } ?: return null
        return withContext(Dispatchers.Default) {
            val resolver = AppWorks.resolver.value
            val current = works?.takeIf { it.snapshot === snapshot && it.resolver === resolver }
                ?: Works(snapshot, resolver, SpokenWork.fromSongs(snapshot.songs, resolver) { it.toWorkInput(it.isPodcast, it.isAudiobook) }).also { works = it }
            val playlists = PlaylistStore.get(context).apply { awaitRead() }.lists.value.map { list ->
                val title = if (list.isFavorites) UiText.Res(R.string.server_favorites) else if (list.name.isBlank()) UiText.Res(R.string.unnamed) else UiText.Raw(list.name)
                AutoPlaylist(list.id, title, list.entries.mapNotNull(current.matcher::find))
            }
            AutoTree(snapshot, current.list, AppResume.store(context).records(), System.currentTimeMillis(), playlists = playlists.filter { it.songs.isNotEmpty() })
        }
    }

    private fun folder(entry: AutoEntry) = entry.copy(playable = false).toItem()

    private fun AutoEntry.toItem(): MediaItem = MediaItem.Builder().setMediaId(id).setMediaMetadata(
        MediaMetadata.Builder()
            .setTitle(title.resolve(context.resources).take(MAX_TEXT))
            .setSubtitle(subtitle?.resolve(context.resources)?.takeIf { it.isNotBlank() }?.take(MAX_TEXT))
            .setIsPlayable(playable)
            .setIsBrowsable(!playable)
            .setMediaType(if (AutoId.parts(id).firstOrNull() == AutoId.STATION) MediaMetadata.MEDIA_TYPE_RADIO_STATION else if (playable) MediaMetadata.MEDIA_TYPE_MUSIC else MediaMetadata.MEDIA_TYPE_FOLDER_MIXED)
            .setArtworkUri(cover?.let(CoverProvider::uri) ?: station?.let(CoverProvider::stationUri) ?: serverCover?.let(CoverProvider::serverUri) ?: icon?.let(::iconUri))
            .setExtras(extras())
            .build(),
    ).build()

    private fun iconUri(icon: Int): Uri =
        Uri.Builder().scheme(ContentResolver.SCHEME_ANDROID_RESOURCE).authority(context.packageName)
            .appendPath("drawable").appendPath(context.resources.getResourceEntryName(icon)).build()

    private fun AutoEntry.extras() = Bundle().apply {
        group?.let { putString(MediaConstants.EXTRAS_KEY_CONTENT_STYLE_GROUP_TITLE, it.resolve(context.resources)) }
        if (!playable) {
            val style = if (grid) MediaConstants.EXTRAS_VALUE_CONTENT_STYLE_GRID_ITEM else MediaConstants.EXTRAS_VALUE_CONTENT_STYLE_LIST_ITEM
            putInt(MediaConstants.EXTRAS_KEY_CONTENT_STYLE_BROWSABLE, style)
            putInt(MediaConstants.EXTRAS_KEY_CONTENT_STYLE_PLAYABLE, style)
        }
        progress?.let {
            putInt(
                MediaConstants.EXTRAS_KEY_COMPLETION_STATUS,
                when {
                    it >= 1 -> MediaConstants.EXTRAS_VALUE_COMPLETION_STATUS_FULLY_PLAYED
                    it > 0 -> MediaConstants.EXTRAS_VALUE_COMPLETION_STATUS_PARTIALLY_PLAYED
                    else -> MediaConstants.EXTRAS_VALUE_COMPLETION_STATUS_NOT_PLAYED
                },
            )
            putDouble(MediaConstants.EXTRAS_KEY_COMPLETION_PERCENTAGE, it)
        }
    }

    private companion object {
        const val TAG = "AutoCallback"

        /** Mehr ist kein Name mehr, und die Suche soll kurz bleiben. */
        const val MAX_QUERY = 200
        /** Unter den 10 Sekunden, die Android Auto höchstens warten soll. */
        const val LOAD_TIMEOUT_MS = 8_000L
        /** Längeres zeigt das Auto nicht, es würde nur die Antwort vergrößern. */
        const val MAX_TEXT = 120
        const val MAX_STATIONS = 10
        const val CHANGE_DELAY_MS = 500L
    }
}
