package strawberrytag.android.ui

import android.app.Activity
import android.app.PendingIntent
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.IntentSenderRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.automirrored.rounded.Undo
import androidx.compose.material3.Card
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.RadioButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch
import strawberrytag.android.R
import strawberrytag.android.sync.AppSync
import strawberrytag.android.sync.TagDecision
import strawberrytag.android.sync.TagProposal
import strawberrytag.android.sync.TagValueText
import strawberrytag.android.sync.TagVersion
import strawberrytag.android.tagging.TagFields
import strawberrytag.android.text
import strawberrytag.android.ui.TagChangesModel.Decision

/** Vorschau der Tag-Änderungen anderer Geräte. Geschrieben wird erst nach der Entscheidung je Feld und der Schreibfreigabe. */
@Composable
fun TagChangesScreen(model: TagChangesModel, onClose: () -> Unit) {
    val sync by AppSync.tagSync.collectAsState()
    val state by model.state.collectAsState()
    val applyLauncher = rememberLauncherForActivityResult(ActivityResultContracts.StartIntentSenderForResult()) {
        if (it.resultCode == Activity.RESULT_OK) model.confirmed()
    }
    val undoLauncher = rememberLauncherForActivityResult(ActivityResultContracts.StartIntentSenderForResult()) {
        if (it.resultCode == Activity.RESULT_OK) model.undo()
    }
    fun request(intent: PendingIntent) = IntentSenderRequest.Builder(intent.intentSender).build()

    val certain = sync.proposals.filter { it.match == TagProposal.Match.CERTAIN }
    val uncertain = sync.proposals.filter { it.match == TagProposal.Match.UNCERTAIN }
    val missing = sync.proposals.count { it.match == TagProposal.Match.MISSING }
    val choices = model.choices(state, certain)

    Column(Modifier.fillMaxSize().statusBarsPadding()) {
        Row(Modifier.padding(start = 4.dp, end = 8.dp, top = 8.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = onClose) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, stringResource(R.string.back)) }
            Text(stringResource(R.string.tag_changes_title), Modifier.weight(1f), style = MaterialTheme.typography.titleLarge)
            IconButton(onClick = { model.undoRequest()?.let { undoLauncher.launch(request(it)) } }, enabled = state.undo.isNotEmpty() && !state.busy) {
                Icon(Icons.AutoMirrored.Rounded.Undo, stringResource(R.string.undo))
            }
        }
        LazyColumn(Modifier.weight(1f).fillMaxWidth(), contentPadding = PaddingValues(horizontal = 16.dp, vertical = 8.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            item { Text(stringResource(R.string.tag_changes_hint), style = MaterialTheme.typography.bodyMedium) }
            state.message?.let { item { Text(it.text(), style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.primary) } }
            if (certain.isEmpty() && uncertain.isEmpty()) item { Text(stringResource(R.string.tag_changes_none), style = MaterialTheme.typography.bodyLarge) }
            items(certain, key = { "song-${it.id}" }) { CertainCard(it, model, state) }
            if (uncertain.isNotEmpty()) item { Text(stringResource(R.string.tag_changes_uncertain), style = MaterialTheme.typography.titleMedium) }
            items(uncertain) { UncertainCard(it) }
            if (missing > 0) item { Text(pluralStringResource(R.plurals.tag_changes_missing, missing, missing), style = MaterialTheme.typography.bodyMedium) }
        }
        Row(Modifier.fillMaxWidth().padding(16.dp), horizontalArrangement = Arrangement.End, verticalAlignment = Alignment.CenterVertically) {
            if (state.busy) LoadingIndicator(Modifier.padding(end = 12.dp))
            Button(onClick = { model.apply(choices)?.let { applyLauncher.launch(request(it)) } }, enabled = choices.isNotEmpty() && !state.busy) {
                Text(stringResource(R.string.tag_changes_apply, choices.size))
            }
        }
    }
}

@Composable
private fun CertainCard(proposal: TagProposal, model: TagChangesModel, state: TagChangesModel.State) {
    val scope = rememberCoroutineScope()
    val song = proposal.id?.let(AppSync::tagSong)
    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Column {
                Text(song?.title.orEmpty(), style = MaterialTheme.typography.titleMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
                Text(song?.let { it.relativePath + it.displayName }.orEmpty(), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
            for (field in proposal.fields) FieldChoice(field, model.decision(state, proposal, field), !state.busy) { model.decide(proposal, field, it) }
            for (name in proposal.unsupported) Text(stringResource(R.string.tag_changes_unsupported, TagValueText.visible(name)), style = MaterialTheme.typography.bodySmall)
            proposal.cover?.let { cover ->
                Text(stringResource(if (cover.removed) R.string.tag_changes_cover_removed else R.string.tag_changes_cover_set), style = MaterialTheme.typography.bodyMedium)
                TextButton(onClick = { scope.launch { AppSync.tagCoverSeen(proposal) } }, enabled = !state.busy) { Text(stringResource(R.string.tag_changes_cover_done)) }
            }
        }
    }
}

@Composable
private fun FieldChoice(field: TagProposal.Field, decision: Decision, enabled: Boolean, onDecide: (Decision) -> Unit) {
    val conflict = field.decision.result == TagDecision.Result.CONFLICT
    Column {
        Text(fieldName(field.name), style = MaterialTheme.typography.titleSmall)
        Text(stringResource(R.string.tag_changes_here, valueText(field.name, field.here)), style = MaterialTheme.typography.bodyMedium)
        if (!field.writable) {
            for (version in field.decision.versions) Text(versionText(field.name, version), style = MaterialTheme.typography.bodyMedium)
            Text(stringResource(R.string.tag_changes_not_storable), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.error)
            return@Column
        }
        if (conflict) Text(reasonText(field.decision.reason), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.error)
        Column(Modifier.selectableGroup()) {
            for (versions in field.decision.versions.groupBy { it.value }.values) {
                val take = Decision.Take(versions.first().value)
                val text = versionText(field.name, versions.first())
                Option(if (conflict) stringResource(R.string.tag_changes_everywhere, text) else text, decision == take, enabled) { onDecide(take) }
            }
            if (conflict && field.decision.versions.none { it.value == field.here }) {
                val keep = Decision.Take(field.here)
                Option(stringResource(R.string.tag_changes_keep), decision == keep, enabled) { onDecide(keep) }
            }
            Option(stringResource(R.string.tag_changes_decline), decision == Decision.Decline, enabled) { onDecide(Decision.Decline) }
            Option(stringResource(R.string.tag_changes_later), decision == Decision.Later, enabled) { onDecide(Decision.Later) }
        }
    }
}

@Composable
private fun Option(text: String, selected: Boolean, enabled: Boolean, onClick: () -> Unit) {
    Row(
        Modifier.fillMaxWidth().selectable(selected = selected, enabled = enabled, role = Role.RadioButton, onClick = onClick).padding(vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        RadioButton(selected = selected, onClick = null, enabled = enabled)
        Text(text, Modifier.padding(start = 12.dp), style = MaterialTheme.typography.bodyMedium)
    }
}

/** Mehrere Titel passen: Erst nach der Wahl stehen die Felder zur Entscheidung. */
@Composable
private fun UncertainCard(proposal: TagProposal) {
    val scope = rememberCoroutineScope()
    val change = proposal.changes.first()
    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
            Text(valueText("title", listOf(change.song.title).filter { it.isNotEmpty() }), style = MaterialTheme.typography.titleMedium)
            for ((name, version) in change.fields) Text("${fieldName(name)}: ${valueText(name, version.value)}", style = MaterialTheme.typography.bodySmall)
            for (id in proposal.candidates) {
                val song = AppSync.tagSong(id) ?: continue
                TextButton(onClick = { scope.launch { AppSync.chooseTagSong(change, id) } }) { Text(song.relativePath + song.displayName) }
            }
        }
    }
}

@Composable
private fun fieldName(field: String): String = when (field) {
    "position" -> stringResource(R.string.tag_changes_position)
    "synced_lyrics" -> stringResource(R.string.tag_changes_synced_lyrics)
    else -> TagFields.label(field).text()
}

@Composable
private fun valueText(field: String, values: List<String>): String = TagValueText.of(field, values).ifEmpty { stringResource(R.string.tag_changes_empty) }

@Composable
private fun versionText(field: String, version: TagVersion): String =
    stringResource(R.string.tag_changes_version, valueText(field, version.value), version.deviceId.take(4))

@Composable
private fun reasonText(reason: TagDecision.Reason?): String = stringResource(
    when (reason) {
        TagDecision.Reason.CHANGED_OUTSIDE -> R.string.tag_changes_conflict_outside
        TagDecision.Reason.UNKNOWN_START -> R.string.tag_changes_conflict_start
        TagDecision.Reason.UNTRUSTED -> R.string.tag_changes_conflict_untrusted
        else -> R.string.tag_changes_conflict_devices
    },
)
