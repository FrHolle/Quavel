package strawberrytag.android.ui

import android.app.Application
import android.net.Uri
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.playback.PlayerConnection
import strawberrytag.android.radio.OwnStation
import strawberrytag.android.radio.RadioBrowser
import strawberrytag.android.radio.RadioException
import strawberrytag.android.radio.RadioList
import strawberrytag.android.radio.RadioStation
import strawberrytag.android.radio.RadioStore
import strawberrytag.android.radio.StationFile
import strawberrytag.android.server.ServerLibrary

/** Zustand des Reiters „Radio“. Ohne Eingabe geht nichts ins Netz. */
class RadioModel(app: Application) : AndroidViewModel(app) {
    data class Filter(val name: String = "", val country: String = "", val tag: String = "") {
        val isEmpty: Boolean get() = name.isBlank() && country.isBlank() && tag.isBlank()
    }

    data class Search(
        val filter: Filter = Filter(),
        val loading: Boolean = false,
        /** null, solange nicht gesucht wurde. */
        val stations: List<RadioStation>? = null,
        val next: Int? = null,
        val error: UiText? = null,
    )

    private val store = RadioStore.get(app)
    private val browser = RadioBrowser()
    val saved: StateFlow<RadioList> = store.stations

    private val _search = MutableStateFlow(Search())
    val search: StateFlow<Search> = _search.asStateFlow()

    private val _server = MutableStateFlow<List<RadioStation>>(emptyList())
    val server: StateFlow<List<RadioStation>> = _server.asStateFlow()

    /** Einträge einer gewählten Datei, bis sie übernommen oder verworfen sind. */
    private val _import = MutableStateFlow<List<StationFile.Entry>?>(null)
    val import: StateFlow<List<StationFile.Entry>?> = _import.asStateFlow()

    private val _message = MutableStateFlow<UiText?>(null)
    val message: StateFlow<UiText?> = _message.asStateFlow()

    private val _busy = MutableStateFlow(false)
    val busy: StateFlow<Boolean> = _busy.asStateFlow()

    private var searchJob: Job? = null

    fun messageShown() { _message.value = null }

    fun setFilter(filter: Filter) = _search.update { it.copy(filter = filter) }

    fun search() {
        val filter = _search.value.filter
        searchJob?.cancel()
        if (filter.isEmpty) return
        _search.value = Search(filter, loading = true)
        searchJob = viewModelScope.launch { load(filter, 0) }
    }

    fun more() {
        val state = _search.value
        val offset = state.next ?: return
        if (state.loading || state.filter.isEmpty) return
        _search.value = state.copy(loading = true, error = null)
        searchJob = viewModelScope.launch { load(state.filter, offset) }
    }

    fun endSearch() {
        searchJob?.cancel()
        _search.value = Search()
    }

    private suspend fun load(filter: Filter, offset: Int) {
        try {
            val page = browser.search(filter.name, filter.country, filter.tag, offset)
            _search.update { old ->
                old.copy(loading = false, stations = (old.stations.orEmpty() + page.stations).distinctBy { it.id }, next = page.nextOffset)
            }
        } catch (e: RadioException) {
            _search.update { it.copy(loading = false, error = UiText.Res(if (e.reason == RadioException.Reason.UNREACHABLE) R.string.radio_directory_unreachable else R.string.radio_directory_failed)) }
        }
    }

    /** Sender des eigenen Servers neu lesen; ohne Server bleibt die Liste leer. */
    fun loadServer(library: ServerLibrary) {
        viewModelScope.launch { _server.value = library.radioStations() }
    }

    fun play(station: RadioStation, player: PlayerConnection) {
        viewModelScope.launch { guarded { player.playStation(OwnStation.playable(station)) } }
    }

    fun setFavorite(station: RadioStation, favorite: Boolean) {
        store.setFavorite(station, favorite)
        if (favorite && !store.stations.value.isFavorite(station)) _message.value = UiText.Res(R.string.radio_full, RadioList.MAX)
    }

    /** Neuer eigener Sender oder Änderung von [old]; [done] erst, wenn er gespeichert ist. */
    fun saveOwn(old: RadioStation?, name: String, address: String, done: () -> Unit) {
        viewModelScope.launch {
            guarded {
                val new = OwnStation.create(name, address)
                val station = if (old == null) new else new.copy(id = old.id, image = old.image, hls = new.hls || (old.hls && new.url == old.url))
                store.saveOwn(station)
                if (store.stations.value.find(station.id) == null) _message.value = UiText.Res(R.string.radio_full, RadioList.MAX)
                done()
            }
        }
    }

    fun delete(station: RadioStation) = store.delete(station.id)

    fun readFile(uri: Uri) {
        viewModelScope.launch {
            guarded {
                val entries = store.readFile(uri)
                if (entries.isEmpty()) _message.value = UiText.Res(R.string.radio_import_empty) else _import.value = entries
            }
        }
    }

    fun cancelImport() { _import.value = null }

    fun import(entries: List<StationFile.Entry>) {
        _import.value = null
        viewModelScope.launch {
            guarded {
                val result = OwnStation.import(entries)
                val added = store.import(result.stations)
                val lines = listOfNotNull(
                    UiText.Count(R.plurals.radio_import_added, added),
                    (result.stations.size - added).takeIf { it > 0 }?.let { UiText.Count(R.plurals.radio_import_known, it) },
                    result.failed.takeIf { it > 0 }?.let { UiText.Count(R.plurals.radio_import_failed, it) },
                )
                _message.value = UiText.Lines(lines)
            }
        }
    }

    fun export(uri: Uri) {
        viewModelScope.launch {
            _message.value = try {
                store.export(uri)
                UiText.Res(R.string.radio_exported)
            } catch (e: CancellationException) {
                throw e
            } catch (_: Exception) {
                UiText.Res(R.string.radio_not_writable)
            }
        }
    }

    /** Nicht „run“: In einer Coroutine wäre damit die gleichnamige Funktion von Kotlin gemeint, die keinen Fehler abfängt. */
    private suspend fun guarded(action: suspend () -> Unit) {
        _busy.value = true
        try {
            action()
        } catch (e: RadioException) {
            _message.value = UiText.Res(radioErrorText(e.reason))
        } finally {
            _busy.value = false
        }
    }
}

/** Die Adresse steht nie in der Meldung, sie kann Zugangsschlüssel enthalten. */
internal fun radioErrorText(reason: RadioException.Reason): Int = when (reason) {
    RadioException.Reason.BAD_ADDRESS -> R.string.radio_bad_address
    RadioException.Reason.NO_HTTPS -> R.string.radio_error_no_https
    RadioException.Reason.NOT_FOUND -> R.string.radio_no_station
    RadioException.Reason.TOO_LARGE -> R.string.radio_too_large
    RadioException.Reason.UNREACHABLE, RadioException.Reason.BAD_RESPONSE -> R.string.radio_error_unreachable
    RadioException.Reason.NOT_WRITABLE -> R.string.radio_not_writable
}
