package strawberrytag.android.lyrics

import android.app.Activity
import android.os.Build
import android.provider.MediaStore
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.IntentSenderRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.AlertDialog
import strawberrytag.android.ui.LoadingIndicator
import strawberrytag.android.ui.FilledTonalButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import strawberrytag.android.ui.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.data.Song
import strawberrytag.android.tagging.TagIO
import strawberrytag.android.text
import strawberrytag.android.uiText

internal sealed interface Search {
    data object Idle : Search
    data object Running : Search
    data class Done(val matches: List<LyricsMatch>) : Search
    data class Failed(val message: UiText) : Search
    /** Songtext aus einer ausgewählten Datei, noch nicht gespeichert. */
    data class Imported(val name: String, val text: String) : Search
}

/**
 * Songtext zum laufenden Titel: zuerst die eingebetteten Lyrics aus den Tags, sonst ein Treffer von LRCLIB.
 * Online gesucht wird nur auf Knopfdruck. Nach der ersten Suche fragt das Panel, ob es für die folgenden
 * Titel ohne Songtext selbst suchen soll; die Antwort gilt nur, solange das Panel offen bleibt.
 * Transkripte (SRT, WebVTT) und LRC-Dateien lassen sich über die Dateiauswahl des Systems öffnen und speichern;
 * bei synchronisiertem Text springt das Antippen einer Zeile dorthin.
 * In die Datei geschrieben wird nur über „In Tags speichern“, mit Schreibfreigabe von Android;
 * vorhandener Text wird nur nach Rückfrage ersetzt.
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun LyricsPanel(
    song: Song?,
    title: String,
    artist: String,
    album: String,
    durationMs: Long,
    positionMs: Long,
    onTap: () -> Unit,
    onSeek: (Long) -> Unit = {},
    spokenWork: Boolean = false,
) {
    val context = LocalContext.current
    val resources = LocalResources.current
    val scope = rememberCoroutineScope()
    val key = song?.id ?: "$artist|$title"
    // Über die Titel hinweg, nur solange das Panel offen ist: null = noch nicht gefragt.
    var follow by remember { mutableStateOf<Boolean?>(null) }
    var askFollow by remember { mutableStateOf(false) }

    // null = wird noch gelesen.
    var embedded by remember(key) { mutableStateOf<String?>(null) }
    var search by remember(key) { mutableStateOf<Search>(Search.Idle) }
    var choice by remember(key) { mutableIntStateOf(0) }
    var confirmReplace by remember(key) { mutableStateOf(false) }
    var saving by remember(key) { mutableStateOf(false) }
    var note by remember(key) { mutableStateOf<UiText?>(null) }

    fun runSearch() {
        search = Search.Running
        choice = 0
        scope.launch {
            val t = song?.title?.ifBlank { null } ?: title
            val a = song?.artist?.ifBlank { null } ?: artist
            val al = song?.album?.ifBlank { null } ?: album
            val d = song?.durationMs?.takeIf { it > 0 } ?: durationMs
            search = runCatching { Lrclib.search(a, t, al, d) }
                .fold({ Search.Done(it) }, { Search.Failed(it.uiText()) })
        }
    }

    LaunchedEffect(key) {
        val tags = song?.let { runCatching { TagIO.read(context, it) }.getOrNull() }
        val lyrics = tags?.values?.get("lyrics").orEmpty()
        embedded = if (Lrc.isSynced(lyrics)) lyrics else tags?.syncedLyrics?.ifBlank { null } ?: lyrics
        // Für Hörwerke wird nie von selbst im Netz gesucht.
        if (follow == true && !spokenWork && embedded.isNullOrBlank() && (song != null || title.isNotBlank())) runSearch()
    }

    val matches = (search as? Search.Done)?.matches.orEmpty()
    val match = matches.getOrNull(choice)
    val imported = search as? Search.Imported
    // Der gefundene oder ausgewählte Text, der sich in die Tags schreiben lässt.
    val found = imported?.text ?: match?.text
    val showFound = embedded.isNullOrBlank() || search !is Search.Idle
    val text = if (showFound && found != null) found else embedded.orEmpty()

    val writeLauncher = rememberLauncherForActivityResult(ActivityResultContracts.StartIntentSenderForResult()) { result ->
        if (result.resultCode != Activity.RESULT_OK || song == null || found == null) { saving = false; return@rememberLauncherForActivityResult }
        scope.launch {
            val clean = LyricsText.forTag(found)
            runCatching { TagIO.write(context, song, mapOf("lyrics" to clean)) }
                .onSuccess { embedded = clean; search = Search.Idle; note = UiText.Res(R.string.lyrics_written) }
                .onFailure { note = UiText.Res(R.string.lyrics_save_failed, it.uiText()) }
            saving = false
        }
    }

    fun requestWrite() {
        val s = song ?: return
        // Gibt es nur am Fernseher mit älterem Android, dort ohne Schreiben in Dateien.
        if (Build.VERSION.SDK_INT < 30) return
        saving = true
        val pending = MediaStore.createWriteRequest(context.contentResolver, listOf(s.uri))
        writeLauncher.launch(IntentSenderRequest.Builder(pending.intentSender).build())
    }

    fun save() {
        val s = song ?: return
        saving = true
        scope.launch {
            // Frisch lesen: Der Text könnte inzwischen im Tag-Editor eingetragen worden sein.
            val current = runCatching { TagIO.read(context, s).values["lyrics"] }.getOrNull().orEmpty()
            if (current.isNotBlank()) { saving = false; confirmReplace = true } else requestWrite()
        }
    }

    val importLauncher = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri == null) return@rememberLauncherForActivityResult
        scope.launch {
            runCatching { LyricsFiles.read(context, uri) }
                .onSuccess { search = it; note = null }
                .onFailure { note = UiText.Res(R.string.lyrics_import_failed, it.uiText()) }
        }
    }
    var exportFormat by rememberSaveable { mutableStateOf(LyricsFiles.Format.Srt) }
    // Der Text zum Zeitpunkt des Tippens: Bis zur Auswahl des Ordners kann schon der nächste Titel laufen.
    var exportText by rememberSaveable { mutableStateOf("") }
    val exportLauncher = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/octet-stream")) { uri ->
        val content = exportText
        exportText = ""
        if (uri == null || content.isEmpty()) return@rememberLauncherForActivityResult
        scope.launch {
            runCatching { LyricsFiles.write(context, uri, content) }
                .onSuccess { note = UiText.Res(R.string.lyrics_saved_as, exportFormat.label) }
                .onFailure { note = UiText.Res(R.string.lyrics_export_failed, it.uiText()) }
        }
    }
    fun export(format: LyricsFiles.Format) {
        val length = song?.durationMs?.takeIf { it > 0 } ?: durationMs
        scope.launch {
            exportFormat = format
            exportText = withContext(Dispatchers.Default) { format.convert(text, length) }
            exportLauncher.launch((song?.fileBaseName ?: title).ifBlank { resources.getString(R.string.lyrics) } + "." + format.extension)
        }
    }

    // Transkripte können tausende Zeilen haben, daher nicht im Aufbau der Oberfläche lesen.
    val lines by produceState(emptyList<Lrc.Line>(), text) { value = withContext(Dispatchers.Default) { Lrc.parse(text) } }
    val listState = rememberLazyListState()
    val current = Lrc.currentLine(lines, positionMs)
    LaunchedEffect(current, lines) { if (current >= 0) listState.animateScrollToItem((current - 3).coerceAtLeast(0)) }

    val colors = MaterialTheme.colorScheme
    Column(
        Modifier.fillMaxSize().clip(RoundedCornerShape(28.dp)).background(colors.surfaceContainer.copy(alpha = 0.7f)),
    ) {
        Box(Modifier.weight(1f).fillMaxWidth().clickable(onClick = onTap)) {
            when {
                embedded == null || (text.isNotBlank() && lines.isEmpty()) -> Unit
                lines.isEmpty() -> Column(Modifier.align(Alignment.Center).padding(24.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                    when (val s = search) {
                        Search.Running -> LoadingIndicator(Modifier.size(32.dp))
                        is Search.Failed -> Text(stringResource(R.string.lyrics_search_failed, s.message.text()), textAlign = TextAlign.Center, color = colors.onSurfaceVariant)
                        is Search.Done -> Text(
                            stringResource(R.string.lyrics_none_anywhere),
                            textAlign = TextAlign.Center, color = colors.onSurfaceVariant,
                        )
                        is Search.Imported, Search.Idle -> Text(
                            stringResource(R.string.lyrics_none),
                            textAlign = TextAlign.Center, color = colors.onSurfaceVariant,
                        )
                    }
                }
                else -> LazyColumn(state = listState, modifier = Modifier.fillMaxSize().padding(horizontal = 20.dp, vertical = 12.dp)) {
                    itemsIndexed(lines) { i, line ->
                        val active = i == current
                        Text(
                            line.text.ifBlank { "♪" },
                            style = if (active) MaterialTheme.typography.titleLarge else MaterialTheme.typography.titleMedium,
                            fontWeight = if (active) FontWeight.Bold else FontWeight.Normal,
                            color = if (active || current < 0) colors.onSurface else colors.onSurfaceVariant.copy(alpha = 0.6f),
                            modifier = (if (line.timeMs >= 0) Modifier.fillMaxWidth().clickable { onSeek(line.timeMs) } else Modifier).padding(vertical = 6.dp),
                        )
                    }
                }
            }
        }

        // Quelle und Aktionen.
        Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp)) {
            val source = when {
                embedded == null -> ""
                imported != null -> stringResource(R.string.lyrics_from_file, imported.name)
                showFound && match != null -> buildString {
                    append("LRCLIB · ").append(match.artist).append(" – ").append(match.title)
                    append(" · ").append(stringResource(if (match.synced.isNotBlank()) R.string.lyrics_synced else R.string.lyrics_unsynced))
                    if (matches.size > 1) append(" · ${choice + 1}/${matches.size}")
                }
                embedded.isNullOrBlank() -> ""
                search is Search.Running -> stringResource(R.string.lyrics_from_tags) + " · " + stringResource(R.string.lyrics_searching)
                search is Search.Failed -> stringResource(R.string.lyrics_from_tags) + " · LRCLIB: " + (search as Search.Failed).message.text()
                search is Search.Done -> stringResource(R.string.lyrics_from_tags) + " · " + stringResource(R.string.lyrics_nothing_found)
                else -> stringResource(R.string.lyrics_from_tags)
            }
            if (source.isNotEmpty()) Text(source, style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant, maxLines = 1, overflow = TextOverflow.Ellipsis)
            note?.let { Text(it.text(), style = MaterialTheme.typography.labelSmall, color = colors.primary) }
            if (askFollow && follow == null && !spokenWork) {
                Text(
                    stringResource(R.string.lyrics_ask_follow),
                    style = MaterialTheme.typography.bodySmall, color = colors.onSurface,
                )
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.End)) {
                    TextButton(onClick = { follow = false; askFollow = false }) { Text(stringResource(R.string.lyrics_follow_no)) }
                    TextButton(onClick = { follow = true; askFollow = false }) { Text(stringResource(R.string.lyrics_follow_yes)) }
                }
            }
            FlowRow(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.End), itemVerticalAlignment = Alignment.CenterVertically) {
                if (embedded != null) LyricsFileMenu(text, onImport = { importLauncher.launch(arrayOf("*/*")) }, onExport = ::export)
                if (embedded != null && search is Search.Idle) {
                    if (embedded.isNullOrBlank()) {
                        FilledTonalButton(onClick = { if (follow == null) askFollow = true; runSearch() }) { Text(stringResource(R.string.lyrics_search_lrclib)) }
                    } else {
                        TextButton(onClick = ::runSearch) { Text(stringResource(R.string.lyrics_search_online)) }
                    }
                }
                if (search is Search.Failed || (search is Search.Done && matches.isEmpty())) {
                    TextButton(onClick = ::runSearch) { Text(stringResource(R.string.lyrics_search_again)) }
                }
                if (showFound && !embedded.isNullOrBlank() && search !is Search.Idle) {
                    TextButton(onClick = { search = Search.Idle }) { Text(stringResource(R.string.lyrics_show_tags)) }
                }
                if (showFound && matches.size > 1) {
                    TextButton(onClick = { choice = (choice + 1) % matches.size }) { Text(stringResource(R.string.lyrics_other_match)) }
                }
                if (showFound && found != null && song != null) {
                    FilledTonalButton(onClick = ::save, enabled = !saving) { Text(stringResource(R.string.lyrics_save_to_tags)) }
                }
            }
        }
    }

    if (confirmReplace) {
        AlertDialog(
            onDismissRequest = { confirmReplace = false },
            title = { Text(stringResource(R.string.lyrics_replace_title)) },
            text = { Text(if (imported != null) stringResource(R.string.lyrics_replace_with_file, imported.name) else stringResource(R.string.lyrics_replace_with_match)) },
            confirmButton = { TextButton(onClick = { confirmReplace = false; requestWrite() }) { Text(stringResource(R.string.replace)) } },
            dismissButton = { TextButton(onClick = { confirmReplace = false }) { Text(stringResource(R.string.cancel)) } },
        )
    }
}
