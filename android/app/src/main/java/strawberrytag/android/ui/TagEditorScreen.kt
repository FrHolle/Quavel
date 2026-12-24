package strawberrytag.android.ui

import android.app.Activity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.IntentSenderRequest
import androidx.activity.result.PickVisualMediaRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.annotation.StringRes
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.Redo
import androidx.compose.material.icons.automirrored.rounded.Undo
import androidx.compose.material.icons.rounded.AutoFixHigh
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.CloudDownload
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.DriveFileRenameOutline
import androidx.compose.material.icons.rounded.Image
import androidx.compose.material.icons.rounded.MoreVert
import androidx.compose.material.icons.rounded.SwapHoriz
import androidx.compose.material.icons.rounded.TextSnippet
import androidx.compose.material.icons.rounded.Visibility
import androidx.compose.material.icons.rounded.VisibilityOff
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.AssistChip
import androidx.compose.material3.Button
import androidx.compose.material3.Checkbox
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.FilterChip
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import strawberrytag.android.data.ImageData
import android.widget.Toast
import strawberrytag.android.Prefs
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.data.formatDuration
import strawberrytag.android.tagging.CoverChoice
import strawberrytag.android.tagging.MbRelease
import strawberrytag.android.tagging.MbReleaseDetail
import strawberrytag.android.tagging.Multi
import strawberrytag.android.tagging.MusicBrainz
import strawberrytag.android.tagging.MbTrack
import strawberrytag.android.tagging.RecordingMatch
import strawberrytag.android.tagging.TrackMatcher
import strawberrytag.android.tagging.TagActions
import strawberrytag.android.tagging.TagEditorModel
import strawberrytag.android.tagging.TagFormat
import strawberrytag.android.tagging.TagEditorState
import strawberrytag.android.tagging.TagFields
import strawberrytag.android.tagging.isM4a
import strawberrytag.android.text
import strawberrytag.android.uiText

private enum class Tool { FilenameToTag, TagToFilename, TagToTag, Actions, MusicBrainz }

@OptIn(ExperimentalMaterial3Api::class, ExperimentalLayoutApi::class)
@Composable
fun TagEditorScreen(model: TagEditorModel, state: TagEditorState, prefs: Prefs, onClose: () -> Unit) {
    val context = LocalContext.current
    val resources = LocalResources.current
    var tool by remember { mutableStateOf<Tool?>(null) }
    var confirmClose by remember { mutableStateOf(false) }
    val single = state.entries.size == 1
    LaunchedEffect(Unit) { model.filenameCharacters = prefs.filenameCharacters }

    val writeLauncher = rememberLauncherForActivityResult(ActivityResultContracts.StartIntentSenderForResult()) {
        if (it.resultCode == Activity.RESULT_OK) model.save()
    }
    val pickScope = rememberCoroutineScope()
    var m4aQuestion by remember { mutableStateOf<CoverChoice?>(null) }
    val pickImage = rememberLauncherForActivityResult(ActivityResultContracts.PickVisualMedia()) { uri ->
        uri ?: return@rememberLauncherForActivityResult
        pickScope.launch {
            // Nur JPEG, PNG und animierte Bilder bis 10 MB; der Typ wird aus dem Inhalt bestimmt, nicht aus der Angabe des Anbieters.
            val choice = withContext(Dispatchers.IO) {
                runCatching {
                    val data = context.contentResolver.openInputStream(uri)?.use { ImageData.readLimited(it) }
                    data?.let { d -> ImageData.coverMimeType(d)?.let { CoverChoice(d, it) } }
                }.getOrNull()
            }
            when {
                choice == null -> Toast.makeText(context, resources.getString(R.string.image_unusable), Toast.LENGTH_LONG).show()
                // Vor dem Verlust einer Animation fragen, wie am Desktop.
                choice.lostInM4a && model.state.value.entries.any { it.song.isM4a } -> m4aQuestion = choice
                else -> model.setCover(choice)
            }
        }
    }

    fun close() { if (state.modifiedCount > 0) confirmClose = true else onClose() }
    BackHandler { close() }

    Column(Modifier.fillMaxSize().imePadding()) {
        TopAppBar(
            title = {
                Column {
                    Text(stringResource(R.string.tags), maxLines = 1)
                    Text(
                        if (single) state.entries.firstOrNull()?.song?.displayName.orEmpty() else pluralStringResource(R.plurals.files_count, state.entries.size, state.entries.size),
                        style = MaterialTheme.typography.bodySmall, maxLines = 1, overflow = TextOverflow.Ellipsis,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
            },
            navigationIcon = { IconButton(onClick = ::close) { Icon(Icons.Rounded.Close, stringResource(R.string.close)) } },
            actions = {
                IconButton(onClick = model::undo, enabled = state.canUndo) { Icon(Icons.AutoMirrored.Rounded.Undo, stringResource(R.string.undo)) }
                IconButton(onClick = model::redo, enabled = state.canRedo) { Icon(Icons.AutoMirrored.Rounded.Redo, stringResource(R.string.redo)) }
                Button(
                    onClick = { model.writeRequest()?.let { writeLauncher.launch(IntentSenderRequest.Builder(it.intentSender).build()) } },
                    enabled = state.modifiedCount > 0 && !state.saving,
                    modifier = Modifier.padding(end = 8.dp),
                ) {
                    if (state.saving) CircularProgressIndicator(Modifier.size(18.dp), strokeWidth = 2.dp)
                    else Text(if (state.modifiedCount > 0) stringResource(R.string.save_count, state.modifiedCount) else stringResource(R.string.save))
                }
            },
        )

        if (state.loading) {
            Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) { CircularProgressIndicator() }
            return@Column
        }

        LazyColumn(Modifier.fillMaxSize(), contentPadding = PaddingValues(16.dp, 4.dp, 16.dp, 32.dp)) {
            item {
                CoverCard(state, onPick = { pickImage.launch(PickVisualMediaRequest(ActivityResultContracts.PickVisualMedia.ImageOnly)) }, onRemove = model::removeCover)
                Spacer(Modifier.height(12.dp))
                // Werkzeuge wie im Konverter-Menü der Desktop-Tag-Tabelle.
                FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    AssistChip({ tool = Tool.FilenameToTag }, { Text(stringResource(R.string.filename_to_tag)) }, leadingIcon = { Icon(Icons.Rounded.SwapHoriz, null) })
                    AssistChip({ tool = Tool.TagToFilename }, { Text(stringResource(R.string.tag_to_filename)) }, leadingIcon = { Icon(Icons.Rounded.DriveFileRenameOutline, null) })
                    AssistChip({ tool = Tool.TagToTag }, { Text(stringResource(R.string.tag_to_tag)) }, leadingIcon = { Icon(Icons.Rounded.TextSnippet, null) })
                    AssistChip({ tool = Tool.Actions }, { Text(stringResource(R.string.actions)) }, leadingIcon = { Icon(Icons.Rounded.AutoFixHigh, null) })
                    AssistChip({ tool = Tool.MusicBrainz }, { Text("MusicBrainz") }, leadingIcon = { Icon(Icons.Rounded.CloudDownload, null) })
                }
                Spacer(Modifier.height(8.dp))
            }
            items(TagFields.form) { field ->
                FieldEditor(field, state.shared(field), state.isFieldModified(field), multi = !single) { model.setField(field, it) }
            }
            if (single) {
                item { FieldEditor(TagFields.FILENAME, state.shared(TagFields.FILENAME), state.isFieldModified(TagFields.FILENAME), multi = false) { model.setField(TagFields.FILENAME, it) } }
                item { FieldEditor("lyrics", state.shared("lyrics"), state.isFieldModified("lyrics"), multi = false, lines = 6) { model.setField("lyrics", it) } }
            }
            if (!single) {
                item {
                    Text(stringResource(R.string.files), style = MaterialTheme.typography.titleMedium, modifier = Modifier.padding(top = 16.dp, bottom = 4.dp))
                }
                items(state.entries, key = { it.song.id }) { e ->
                    Row(Modifier.padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                        Text(if (e.isModified) "*" else " ", color = MaterialTheme.colorScheme.error, fontWeight = FontWeight.Bold, modifier = Modifier.width(14.dp))
                        Column(Modifier.weight(1f)) {
                            Text(e.value(TagFields.FILENAME) + "." + e.song.fileExtension, maxLines = 1, overflow = TextOverflow.Ellipsis,
                                color = if (e.changes.containsKey(TagFields.FILENAME)) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurface)
                            Text("${e.value("track")} · ${e.value("artist")} – ${e.value("title")}", style = MaterialTheme.typography.bodySmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        }
                    }
                }
            }
        }
    }

    tool?.let { t ->
        ModalBottomSheet(
            onDismissRequest = { tool = null; model.clearPreview() },
            sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true),
            containerColor = MaterialTheme.colorScheme.surfaceContainer,
        ) {
            when (t) {
                Tool.FilenameToTag -> ConverterSheet(
                    stringResource(R.string.filename_to_tag), stringResource(R.string.pattern), "filename_to_tag",
                    listOf("%track% - %artist% - %title%", "%artist% - %title%", "%artist%/%album%/%track% %title%", "%track%. %title%"),
                    stringResource(R.string.filename_to_tag_hint), state, prefs,
                    onPreview = model::previewFilenameToTag, onApply = { model.applyFilenameToTag(it); tool = null },
                )
                Tool.TagToFilename -> {
                    var characters by remember { mutableStateOf(prefs.filenameCharacters) }
                    ConverterSheet(
                        stringResource(R.string.tag_to_filename), stringResource(R.string.format), "tag_to_filename",
                        listOf("%track2% - %artist% - %title%", "%artist% - %title%", "%track2% %title%"),
                        stringResource(R.string.tag_to_filename_hint), state, prefs,
                        previewKey = characters,
                        options = { FilenameCharactersChoice(characters) { characters = it } },
                        onPreview = { model.previewTagToFilename(it, characters) },
                        onApply = {
                            prefs.filenameCharacters = characters
                            model.filenameCharacters = characters
                            model.applyTagToFilename(it, characters)
                            tool = null
                        },
                    )
                }
                Tool.TagToTag -> TagToTagSheet(state, prefs, model) { tool = null }
                Tool.Actions -> ActionsSheet(state, prefs, model) { tool = null }
                Tool.MusicBrainz -> MusicBrainzSheet(state, prefs, model) { tool = null }
            }
        }
    }

    state.message?.let { msg ->
        if (state.saveFailed) {
            AlertDialog(onDismissRequest = model::consumeMessage, confirmButton = { TextButton(onClick = model::consumeMessage) { Text(stringResource(R.string.ok)) } }, text = { Text(msg.text()) })
        } else {
            LaunchedEffect(msg) { kotlinx.coroutines.delay(2500); model.consumeMessage() }
            Box(Modifier.fillMaxSize().padding(16.dp), contentAlignment = Alignment.BottomCenter) {
                Surface(shape = RoundedCornerShape(16.dp), color = MaterialTheme.colorScheme.inverseSurface, contentColor = MaterialTheme.colorScheme.inverseOnSurface) {
                    Text(msg.text(), Modifier.padding(horizontal = 20.dp, vertical = 14.dp))
                }
            }
        }
    }
    m4aQuestion?.let { choice ->
        AnimatedCoverDialog(
            // Ohne andere Dateien gäbe es nichts zum Einbetten.
            canSkip = state.entries.any { !it.song.isM4a },
            onStill = {
                m4aQuestion = null
                pickScope.launch {
                    val still = withContext(Dispatchers.Default) { runCatching { ImageData.stillJpeg(choice.data) }.getOrNull() }
                    if (still != null) model.setCover(choice.withStill(still))
                    else Toast.makeText(context, resources.getString(R.string.still_failed), Toast.LENGTH_LONG).show()
                }
            },
            onSkip = { m4aQuestion = null; model.setCover(choice) },
            onCancel = { m4aQuestion = null },
        )
    }
    if (confirmClose) {
        AlertDialog(
            onDismissRequest = { confirmClose = false },
            title = { Text(stringResource(R.string.discard_title)) },
            text = { Text(pluralStringResource(R.plurals.discard_text, state.modifiedCount, state.modifiedCount)) },
            confirmButton = { TextButton(onClick = { confirmClose = false; onClose() }) { Text(stringResource(R.string.discard)) } },
            dismissButton = { TextButton(onClick = { confirmClose = false }) { Text(stringResource(R.string.keep_editing)) } },
        )
    }
}

@Composable
private fun CoverCard(state: TagEditorState, onPick: () -> Unit, onRemove: () -> Unit) {
    val covers = state.entries.map { it.cover }
    val same = covers.all { a -> covers.first()?.contentEquals(a) ?: (a == null) }
    val modified = state.entries.any { it.coverChange != strawberrytag.android.tagging.CoverChange.Keep }
    Surface(shape = RoundedCornerShape(24.dp), color = MaterialTheme.colorScheme.surfaceContainer) {
        Row(Modifier.padding(12.dp), verticalAlignment = Alignment.CenterVertically) {
            ArtworkImage(null, Modifier.size(96.dp), RoundedCornerShape(16.dp), data = covers.firstOrNull())
            Spacer(Modifier.width(14.dp))
            Column(Modifier.weight(1f)) {
                Text(
                    when {
                        !same -> stringResource(R.string.covers_differ)
                        covers.firstOrNull() == null -> stringResource(R.string.cover_none)
                        else -> stringResource(R.string.cover_embedded)
                    } + if (modified) " *" else "",
                    fontWeight = FontWeight.SemiBold,
                    color = if (modified) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurface,
                )
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    OutlinedButton(onClick = onPick) { Icon(Icons.Rounded.Image, null, Modifier.size(18.dp)); Spacer(Modifier.width(4.dp)); Text(stringResource(R.string.image)) }
                    OutlinedButton(onClick = onRemove, enabled = covers.any { it != null }) { Icon(Icons.Rounded.DeleteOutline, null, Modifier.size(18.dp)) }
                }
            }
        }
    }
}

/** Ein Feld des Feld-Panels; übernommen wird mit „Fertig“ oder beim Verlassen des Feldes. */
@Composable
private fun FieldEditor(field: String, shared: String, modified: Boolean, multi: Boolean, lines: Int = 1, onCommit: (String) -> Unit) {
    var text by remember(shared) { mutableStateOf(shared) }
    var menu by remember { mutableStateOf(false) }
    val commit = { if (text != shared) onCommit(text) }
    OutlinedTextField(
        value = text,
        onValueChange = { text = it },
        label = { Text(TagFields.label(field).text() + if (modified) " *" else "", fontWeight = if (modified) FontWeight.Bold else null) },
        modifier = Modifier
            .fillMaxWidth()
            .padding(vertical = 3.dp)
            .onFocusChanged { if (!it.isFocused) commit() }
            .let { if (lines > 1) it.heightIn(min = 140.dp) else it },
        singleLine = lines == 1,
        minLines = lines,
        keyboardOptions = KeyboardOptions(
            keyboardType = if (field in TagFields.numeric) KeyboardType.Number else KeyboardType.Text,
            imeAction = if (lines == 1) ImeAction.Done else ImeAction.Default,
        ),
        keyboardActions = KeyboardActions(onDone = { commit() }),
        textStyle = MaterialTheme.typography.bodyLarge.copy(
            color = if (modified) MaterialTheme.colorScheme.error else if (text == Multi.KEEP) MaterialTheme.colorScheme.onSurfaceVariant else MaterialTheme.colorScheme.onSurface,
        ),
        trailingIcon = if (multi) ({
            Box {
                IconButton(onClick = { menu = true }) { Icon(Icons.Rounded.MoreVert, stringResource(R.string.options)) }
                DropdownMenu(menu, { menu = false }) {
                    DropdownMenuItem(text = { Text(stringResource(R.string.keep_values)) }, onClick = { text = shared; menu = false })
                    DropdownMenuItem(text = { Text(stringResource(R.string.blank_field)) }, onClick = { text = ""; onCommit(Multi.BLANK); menu = false })
                }
            }
        }) else null,
        shape = RoundedCornerShape(14.dp),
    )
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun ConverterSheet(
    title: String, label: String, key: String, defaults: List<String>, hint: String,
    state: TagEditorState, prefs: Prefs,
    previewKey: Any? = null, options: @Composable () -> Unit = {},
    onPreview: (String) -> Unit, onApply: (String) -> Unit,
) {
    val recent = remember { prefs.recent(key, defaults) }
    var pattern by remember { mutableStateOf(recent.first()) }
    LaunchedEffect(pattern, previewKey) { onPreview(pattern) }
    Column(Modifier.verticalScroll(rememberScrollState()).padding(horizontal = 20.dp).padding(bottom = 24.dp)) {
        Text(title, style = MaterialTheme.typography.titleLarge)
        Spacer(Modifier.height(8.dp))
        OutlinedTextField(pattern, { pattern = it }, Modifier.fillMaxWidth(), label = { Text(label) }, singleLine = true, shape = RoundedCornerShape(14.dp))
        Text(hint, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant, modifier = Modifier.padding(vertical = 4.dp))
        FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            recent.forEach { r -> FilterChip(selected = r == pattern, onClick = { pattern = r }, label = { Text(r, maxLines = 1) }) }
        }
        options()
        PreviewList(state)
        Button(
            onClick = { prefs.remember(key, pattern, defaults); onApply(pattern) },
            enabled = state.preview.any { it.second.isNotEmpty() },
            modifier = Modifier.fillMaxWidth(),
        ) {
            val count = state.preview.count { it.second.isNotEmpty() }
            Text(pluralStringResource(R.plurals.apply_files, count, count))
        }
    }
}

/** Auswahl, wie in Dateinamen nicht erlaubte Zeichen ersetzt werden, wie im Konverter am Desktop. */
@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun FilenameCharactersChoice(selected: TagFormat.FilenameCharacters, onSelect: (TagFormat.FilenameCharacters) -> Unit) {
    Text(stringResource(R.string.characters_title), style = MaterialTheme.typography.titleSmall, modifier = Modifier.padding(top = 8.dp))
    FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        TagFormat.FilenameCharacters.entries.forEach { c ->
            val label = when (c) {
                TagFormat.FilenameCharacters.Similar -> stringResource(R.string.characters_similar)
                TagFormat.FilenameCharacters.Ascii -> stringResource(R.string.characters_ascii)
                TagFormat.FilenameCharacters.Underscore -> stringResource(R.string.characters_underscore)
            }
            FilterChip(selected = c == selected, onClick = { onSelect(c) }, label = { Text(label) })
        }
    }
    Text(
        stringResource(R.string.characters_hint),
        style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
    )
}

@Composable
private fun PreviewList(state: TagEditorState) {
    Text(stringResource(R.string.preview), style = MaterialTheme.typography.titleSmall, modifier = Modifier.padding(top = 12.dp, bottom = 4.dp))
    LazyColumn(Modifier.heightIn(max = 280.dp)) {
        items(state.preview) { (file, changes) ->
            Column(Modifier.padding(vertical = 4.dp)) {
                Text(file, style = MaterialTheme.typography.labelMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
                Text(
                    if (changes.isEmpty()) stringResource(R.string.preview_unchanged) else changes.entries.map { "${TagFields.label(it.key).text()}: ${it.value}" }.joinToString("  ·  "),
                    style = MaterialTheme.typography.bodySmall,
                    color = if (changes.isEmpty()) MaterialTheme.colorScheme.onSurfaceVariant else MaterialTheme.colorScheme.primary,
                )
            }
            HorizontalDivider()
        }
    }
    Spacer(Modifier.height(12.dp))
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun TagToTagSheet(state: TagEditorState, prefs: Prefs, model: TagEditorModel, onDone: () -> Unit) {
    val defaults = listOf("%title% (%year%)", "%artist%", "%album% [%year%]")
    val recent = remember { prefs.recent("tag_to_tag", defaults) }
    var target by remember { mutableStateOf("title") }
    var format by remember { mutableStateOf(recent.first()) }
    LaunchedEffect(target, format) { model.previewTagToTag(target, format) }
    Column(Modifier.padding(horizontal = 20.dp).padding(bottom = 24.dp)) {
        Text(stringResource(R.string.tag_to_tag), style = MaterialTheme.typography.titleLarge)
        Text(stringResource(R.string.target_field), style = MaterialTheme.typography.titleSmall, modifier = Modifier.padding(top = 8.dp))
        FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            TagFields.form.forEach { f -> FilterChip(selected = f == target, onClick = { target = f }, label = { Text(TagFields.label(f).text()) }) }
        }
        OutlinedTextField(format, { format = it }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.format)) }, singleLine = true, shape = RoundedCornerShape(14.dp))
        FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            recent.forEach { r -> FilterChip(selected = r == format, onClick = { format = r }, label = { Text(r) }) }
        }
        PreviewList(state)
        Button(onClick = { prefs.remember("tag_to_tag", format, defaults); model.applyTagToTag(target, format); onDone() }, modifier = Modifier.fillMaxWidth()) { Text(stringResource(R.string.apply)) }
    }
}

@Composable
private fun ActionsSheet(state: TagEditorState, prefs: Prefs, model: TagEditorModel, onDone: () -> Unit) {
    val groups = remember { prefs.actionGroups }
    var selected by remember { mutableStateOf<TagActions.Group?>(null) }
    LaunchedEffect(selected) { selected?.let(model::previewGroup) ?: model.clearPreview() }
    Column(Modifier.padding(horizontal = 20.dp).padding(bottom = 24.dp)) {
        Text(stringResource(R.string.actions), style = MaterialTheme.typography.titleLarge)
        Text(stringResource(R.string.actions_hint), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        groups.forEach { g ->
            Surface(
                shape = RoundedCornerShape(16.dp),
                color = if (g == selected) MaterialTheme.colorScheme.primaryContainer else MaterialTheme.colorScheme.surfaceContainerHigh,
                modifier = Modifier.fillMaxWidth().padding(vertical = 4.dp).clickable { selected = g },
            ) {
                Column(Modifier.padding(14.dp)) {
                    Text(g.name, fontWeight = FontWeight.SemiBold)
                    g.actions.forEach { a -> Text("• " + a.description().text(), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant) }
                }
            }
        }
        if (selected != null) {
            PreviewList(state)
            Button(onClick = { selected?.let(model::runGroup); onDone() }, modifier = Modifier.fillMaxWidth(), enabled = state.preview.any { it.second.isNotEmpty() }) {
                val count = state.preview.count { it.second.isNotEmpty() }
                Text(pluralStringResource(R.plurals.run_files, count, count))
            }
        }
    }
}

private enum class MbMode(@get:StringRes val label: Int) {
    Album(R.string.mb_album), Song(R.string.mb_song), Fingerprint(R.string.mb_fingerprint)
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun MusicBrainzSheet(state: TagEditorState, prefs: Prefs, model: TagEditorModel, onDone: () -> Unit) {
    val scope = rememberCoroutineScope()
    val single = state.entries.size == 1
    fun shared(f: String) = state.shared(f).takeUnless { it == Multi.KEEP }.orEmpty()
    var mode by remember { mutableStateOf(if (single) MbMode.Song else MbMode.Album) }
    var artist by remember { mutableStateOf(shared("albumartist").ifBlank { shared("artist") }) }
    var album by remember { mutableStateOf(shared("album")) }
    var title by remember { mutableStateOf(if (single) shared("title") else "") }
    var songArtist by remember { mutableStateOf(shared("artist")) }
    var apiKey by remember { mutableStateOf(prefs.acoustIdKey) }
    var showKey by remember { mutableStateOf(false) }
    var busy by remember { mutableStateOf(false) }
    var error by remember { mutableStateOf<UiText?>(null) }
    var releases by remember { mutableStateOf<List<MbRelease>>(emptyList()) }
    var recordings by remember { mutableStateOf<List<RecordingMatch>>(emptyList()) }
    var detail by remember { mutableStateOf<MbReleaseDetail?>(null) }
    // Bei einem gewählten Lied steht die Position fest, statt sie zu schätzen.
    var forced by remember { mutableStateOf<Map<Int, MbTrack>>(emptyMap()) }
    var fields by remember { mutableStateOf(setOf("title", "artist", "album", "albumartist", "track", "disc", "year")) }
    var withCover by remember { mutableStateOf(true) }

    fun openRelease(id: String, pick: RecordingMatch? = null) {
        busy = true; error = null
        scope.launch {
            runCatching { MusicBrainz.release(id) }
                .onSuccess { d ->
                    val track = if (pick != null && single) {
                        d.tracks.firstOrNull { it.recordingId == pick.recordingId && it.position == pick.position }
                            ?: d.tracks.firstOrNull { it.disc == pick.disc && it.position == pick.position }
                    } else null
                    forced = track?.let { mapOf(0 to it) }.orEmpty()
                    detail = d
                }
                .onFailure { error = it.uiText() }
            busy = false
        }
    }

    Column(Modifier.padding(horizontal = 20.dp).padding(bottom = 24.dp)) {
        Text("MusicBrainz", style = MaterialTheme.typography.titleLarge)
        val d = detail
        if (d == null) {
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                MbMode.entries.forEach { m -> FilterChip(selected = mode == m, onClick = { mode = m; error = null }, label = { Text(stringResource(m.label)) }) }
            }
            Text(
                when (mode) {
                    MbMode.Album -> stringResource(R.string.mb_album_hint)
                    MbMode.Song -> stringResource(R.string.mb_song_hint)
                    MbMode.Fingerprint -> stringResource(R.string.mb_fingerprint_hint)
                },
                style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            when (mode) {
                MbMode.Album -> {
                    OutlinedTextField(artist, { artist = it }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.field_artist)) }, singleLine = true, shape = RoundedCornerShape(14.dp))
                    OutlinedTextField(album, { album = it }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.field_album)) }, singleLine = true, shape = RoundedCornerShape(14.dp))
                    Button(
                        onClick = {
                            busy = true; error = null
                            scope.launch {
                                runCatching { MusicBrainz.searchReleases(artist, album) }
                                    .onSuccess { releases = it }.onFailure { error = it.uiText() }
                                busy = false
                            }
                        },
                        enabled = !busy, modifier = Modifier.fillMaxWidth().padding(vertical = 8.dp),
                    ) { Text(stringResource(R.string.mb_search_album)) }
                }
                MbMode.Song -> {
                    OutlinedTextField(title, { title = it }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.field_title)) }, singleLine = true, shape = RoundedCornerShape(14.dp))
                    OutlinedTextField(songArtist, { songArtist = it }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.mb_artist_optional)) }, singleLine = true, shape = RoundedCornerShape(14.dp))
                    Button(
                        onClick = {
                            busy = true; error = null
                            scope.launch {
                                runCatching { MusicBrainz.searchRecordings(title, songArtist) }
                                    .onSuccess { recordings = it; if (it.isEmpty()) error = UiText.Res(R.string.mb_nothing_found) }.onFailure { error = it.uiText() }
                                busy = false
                            }
                        },
                        enabled = !busy && title.isNotBlank(), modifier = Modifier.fillMaxWidth().padding(vertical = 8.dp),
                    ) { Text(stringResource(R.string.mb_search_song)) }
                }
                MbMode.Fingerprint -> {
                    OutlinedTextField(
                        apiKey, { apiKey = it }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.acoustid_key)) }, singleLine = true,
                        shape = RoundedCornerShape(14.dp),
                        visualTransformation = if (showKey) VisualTransformation.None else PasswordVisualTransformation(),
                        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password, autoCorrectEnabled = false),
                        trailingIcon = {
                            IconButton(onClick = { showKey = !showKey }) {
                                Icon(if (showKey) Icons.Rounded.VisibilityOff else Icons.Rounded.Visibility, if (showKey) stringResource(R.string.acoustid_key_hide) else stringResource(R.string.acoustid_key_show))
                            }
                        },
                        supportingText = { Text(stringResource(R.string.acoustid_key_hint)) },
                    )
                    val progress = state.identifying
                    if (progress == null) {
                        Button(
                            onClick = { prefs.acoustIdKey = apiKey; model.identify(apiKey.trim()) },
                            enabled = apiKey.isNotBlank(), modifier = Modifier.fillMaxWidth().padding(vertical = 8.dp),
                        ) { Text(if (state.acoustId.isEmpty()) pluralStringResource(R.plurals.identify_files, state.entries.size, state.entries.size) else stringResource(R.string.identify_again)) }
                    } else {
                        Text(stringResource(R.string.identify_progress, progress.first, progress.second), modifier = Modifier.padding(top = 8.dp))
                        LinearProgressIndicator(progress = { progress.first.toFloat() / progress.second.coerceAtLeast(1) }, modifier = Modifier.fillMaxWidth().padding(vertical = 6.dp))
                        TextButton(onClick = { model.cancelIdentify() }) { Text(stringResource(R.string.cancel)) }
                    }
                    state.identifyError?.let { Text(it.text(), color = MaterialTheme.colorScheme.error) }
                }
            }
            if (busy) CircularProgressIndicator(Modifier.align(Alignment.CenterHorizontally))
            error?.let { Text(it.text(), color = MaterialTheme.colorScheme.error) }
            LazyColumn(Modifier.heightIn(max = 360.dp)) {
                when (mode) {
                    MbMode.Album -> items(releases, key = { it.id }) { r ->
                        ResultRow(
                            "${r.artist} – ${r.title}",
                            listOf(r.date, r.country, r.format, pluralStringResource(R.plurals.tracks_count, r.trackCount, r.trackCount), r.label).filter { it.isNotBlank() }.joinToString(" · "),
                        ) { openRelease(r.id) }
                    }
                    MbMode.Song -> items(recordings) { m -> RecordingRow(m) { openRelease(m.releaseId, m) } }
                    MbMode.Fingerprint -> {
                        val matches = state.entries.map { state.acoustId[it.song.id].orEmpty() }
                        if (single) {
                            // Ein Lied: jede Ausgabe, auf der die erkannte Aufnahme vorkommt.
                            val list = matches.first().distinctBy { Triple(it.releaseId, it.disc, it.position) }.sortedByDescending { it.score }
                            items(list) { m -> RecordingRow(m) { openRelease(m.releaseId, m) } }
                        } else {
                            val candidates = TrackMatcher.releaseCandidates(matches)
                            val unknown = state.entries.count { state.acoustId.containsKey(it.song.id) && state.acoustId[it.song.id].isNullOrEmpty() }
                            if (unknown > 0) item { Text(pluralStringResource(R.plurals.identify_unknown, unknown, unknown), style = MaterialTheme.typography.bodySmall) }
                            items(candidates, key = { it.match.releaseId }) { c ->
                                val m = c.match
                                ResultRow(
                                    "${m.releaseArtist} – ${m.releaseTitle}",
                                    listOf(stringResource(R.string.identified_files, c.files, state.entries.size), m.date, m.country, pluralStringResource(R.plurals.tracks_count, m.trackCount, m.trackCount)).filter { it.isNotBlank() }.joinToString(" · "),
                                ) { openRelease(m.releaseId) }
                            }
                        }
                    }
                }
            }
        } else {
            val plan = remember(d, forced, state.acoustId) { model.planRelease(d, forced) }
            Text("${d.release.artist} – ${d.release.title}", style = MaterialTheme.typography.titleMedium, modifier = Modifier.padding(top = 8.dp))
            Text(
                pluralStringResource(R.plurals.assigned_files, state.entries.size, plan.size, state.entries.size),
                style = MaterialTheme.typography.bodySmall,
            )
            FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                listOf("title", "artist", "album", "albumartist", "track", "disc", "year").forEach { f ->
                    FilterChip(selected = f in fields, onClick = { fields = if (f in fields) fields - f else fields + f }, label = { Text(TagFields.label(f).text()) })
                }
            }
            Row(verticalAlignment = Alignment.CenterVertically) {
                Checkbox(withCover, { withCover = it }); Text(stringResource(R.string.embed_cover_art))
            }
            LazyColumn(Modifier.heightIn(max = 260.dp)) {
                items(state.entries.size) { i ->
                    val t = plan[i]
                    Column(Modifier.padding(vertical = 3.dp)) {
                        Text(state.entries[i].song.displayName, style = MaterialTheme.typography.bodySmall, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        if (t != null) {
                            Text(
                                "→ ${if (d.discCount > 1) "${t.disc}." else ""}${t.position}  ${t.title}  ·  ${formatDuration(t.lengthMs)}",
                                style = MaterialTheme.typography.bodySmall, fontWeight = FontWeight.SemiBold,
                            )
                        } else {
                            Text(stringResource(R.string.no_safe_match), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.error)
                        }
                    }
                }
            }
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.padding(top = 8.dp)) {
                OutlinedButton(onClick = { detail = null; forced = emptyMap() }) { Text(stringResource(R.string.back)) }
                Button(
                    onClick = {
                        busy = true
                        scope.launch {
                            val cover = if (withCover) MusicBrainz.cover(d.release.id) else null
                            model.applyRelease(d, fields, cover, plan)
                            busy = false
                            onDone()
                        }
                    },
                    enabled = !busy && plan.isNotEmpty(), modifier = Modifier.weight(1f),
                ) { Text(if (busy) stringResource(R.string.loading_cover) else stringResource(R.string.apply_to_tags)) }
            }
        }
    }
}

@Composable
private fun ResultRow(title: String, subtitle: String, onClick: () -> Unit) {
    Column(Modifier.fillMaxWidth().clickable(onClick = onClick).padding(vertical = 8.dp)) {
        Text(title, fontWeight = FontWeight.SemiBold)
        Text(subtitle, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
    }
    HorizontalDivider()
}

@Composable
private fun RecordingRow(m: RecordingMatch, onClick: () -> Unit) = ResultRow(
    "${m.title} – ${m.artist}",
    listOf(
        m.releaseTitle, m.date.take(4), m.country,
        (if (m.discCount > 1 || m.disc > 1) stringResource(R.string.disc_number, m.disc) + ", " else "") +
            if (m.trackCount > 0) stringResource(R.string.track_position_of, m.position, m.trackCount) else stringResource(R.string.track_position, m.position),
        if (m.lengthMs > 0) formatDuration(m.lengthMs) else "",
    ).filter { it.isNotBlank() }.joinToString(" · "),
    onClick,
)
