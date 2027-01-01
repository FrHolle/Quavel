package strawberrytag.android.ui

import android.app.Application
import android.app.PendingIntent
import android.provider.MediaStore
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.data.Song
import strawberrytag.android.sync.AppSync
import strawberrytag.android.sync.TagApplier
import strawberrytag.android.sync.TagChoice
import strawberrytag.android.sync.TagProposal

/** Die Entscheidungen in der Vorschau der Tag-Änderungen, bis sie angewendet sind. */
class TagChangesModel(app: Application) : AndroidViewModel(app) {
    sealed interface Decision {
        /** Dieser Wert gilt; bei einem Konflikt für alle Geräte. */
        data class Take(val value: List<String>) : Decision
        data object Decline : Decision
        data object Later : Decision
    }

    data class State(
        /** Nur, was der Nutzer selbst gewählt hat, nach [key]. */
        val decisions: Map<String, Decision> = emptyMap(),
        val busy: Boolean = false,
        val undo: List<TagApplier.Taken> = emptyList(),
        val message: UiText? = null,
    )

    private val _state = MutableStateFlow(State())
    val state: StateFlow<State> = _state.asStateFlow()

    /** Wartet auf die Schreibfreigabe. */
    private var pending: List<TagChoice> = emptyList()

    /** Nach dem Schreiben von Dateien. */
    var onSaved: (List<Song>) -> Unit = {}

    fun key(proposal: TagProposal, field: TagProposal.Field) = "${proposal.id}/${field.key}"

    fun decide(proposal: TagProposal, field: TagProposal.Field, decision: Decision) =
        _state.update { it.copy(decisions = it.decisions + (key(proposal, field) to decision)) }

    /** Die Entscheidungen der ersten [MAX_FILES] Dateien. */
    fun choices(state: State, proposals: List<TagProposal>): List<TagChoice> = proposals.filter { it.match == TagProposal.Match.CERTAIN }.map { proposal ->
        proposal.fields.filter { it.writable }.mapNotNull { field ->
            when (val decision = decision(state, proposal, field)) {
                is Decision.Take -> TagChoice(proposal, field, decision.value)
                Decision.Decline -> TagChoice(proposal, field, null)
                Decision.Later -> null
            }
        }
    }.filter { it.isNotEmpty() }.take(MAX_FILES).flatten()

    fun decision(state: State, proposal: TagProposal, field: TagProposal.Field): Decision =
        state.decisions[key(proposal, field)] ?: if (field.preselected) Decision.Take(field.decision.value) else Decision.Later

    /** Die Anfrage für die Schreibfreigabe; null, wenn keine Datei geändert wird, dann ist schon alles erledigt. */
    fun apply(choices: List<TagChoice>): PendingIntent? {
        if (_state.value.busy || choices.isEmpty()) return null
        pending = choices
        val request = request(choices.filter { it.value != null && it.value != it.field.here }.mapNotNull { it.proposal.collectionId })
        if (request == null) confirmed()
        return request
    }

    fun undoRequest(): PendingIntent? = request(_state.value.undo.map { it.collectionId })

    private fun request(ids: List<Long>): PendingIntent? {
        val uris = ids.distinct().mapNotNull { AppSync.songByCollectionId(it)?.uri }
        return if (uris.isEmpty()) null else MediaStore.createWriteRequest(getApplication<Application>().contentResolver, uris)
    }

    /** Nach erteilter Freigabe. */
    fun confirmed() {
        val choices = pending
        pending = emptyList()
        if (choices.isNotEmpty()) change { AppSync.applyTags(choices) }
    }

    fun undo() {
        val taken = _state.value.undo
        if (taken.isNotEmpty()) change { AppSync.undoTags(taken) }
    }

    private fun change(block: suspend () -> TagApplier.Result?) {
        if (_state.value.busy) return
        _state.update { it.copy(busy = true, message = null) }
        viewModelScope.launch {
            val result = runCatching { block() }
            val done = result.getOrNull()
            val errors = done?.errors.orEmpty().map { (id, text) -> UiText.Res(R.string.file_error, AppSync.songByCollectionId(id)?.displayName.orEmpty(), text) }
            val message = when {
                done == null -> UiText.Res(R.string.tag_changes_failed)
                errors.isNotEmpty() -> UiText.Lines(listOf(UiText.Res(R.string.save_errors)) + errors)
                done.written.isNotEmpty() -> UiText.Count(R.plurals.files_saved, done.written.size)
                else -> null
            }
            _state.update { it.copy(busy = false, undo = if (done == null || done.written.isEmpty()) it.undo else done.undo, message = message) }
            val saved = done?.written.orEmpty().mapNotNull(AppSync::songByCollectionId)
            if (saved.isNotEmpty()) onSaved(saved)
        }
    }

    companion object {
        /** So viele Dateien auf einmal; Android begrenzt die Freigabe. */
        const val MAX_FILES = 500
    }
}
