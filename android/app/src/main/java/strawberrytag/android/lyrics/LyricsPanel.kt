package strawberrytag.android.lyrics

import android.app.Activity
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
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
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
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import strawberrytag.android.data.Song
import strawberrytag.android.tagging.TagIO

internal sealed interface Search {
    data object Idle : Search
    data object Running : Search
    data class Done(val matches: List<LyricsMatch>) : Search
    data class Failed(val message: String) : Search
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
    var note by remember(key) { mutableStateOf<String?>(null) }

    fun runSearch() {
        search = Search.Running
        choice = 0
        scope.launch {
            val t = song?.title?.ifBlank { null } ?: title
            val a = song?.artist?.ifBlank { null } ?: artist
            val al = song?.album?.ifBlank { null } ?: album
            val d = song?.durationMs?.takeIf { it > 0 } ?: durationMs
            search = runCatching { Lrclib.search(a, t, al, d) }
                .fold({ Search.Done(it) }, { Search.Failed(it.message ?: it.javaClass.simpleName) })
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
                .onSuccess { embedded = clean; search = Search.Idle; note = "Songtext in die Datei geschrieben" }
                .onFailure { note = "Speichern fehlgeschlagen: ${it.message}" }
            saving = false
        }
    }

    fun requestWrite() {
        val s = song ?: return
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
                .onFailure { note = "Import fehlgeschlagen: ${it.message}" }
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
                .onSuccess { note = "Als ${exportFormat.label} gespeichert" }
                .onFailure { note = "Export fehlgeschlagen: ${it.message}" }
        }
    }
    fun export(format: LyricsFiles.Format) {
        val length = song?.durationMs?.takeIf { it > 0 } ?: durationMs
        scope.launch {
            exportFormat = format
            exportText = withContext(Dispatchers.Default) { format.convert(text, length) }
            exportLauncher.launch((song?.fileBaseName ?: title).ifBlank { "Songtext" } + "." + format.extension)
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
                        Search.Running -> CircularProgressIndicator(Modifier.size(32.dp))
                        is Search.Failed -> Text("Suche bei LRCLIB fehlgeschlagen:\n${s.message}", textAlign = TextAlign.Center, color = colors.onSurfaceVariant)
                        is Search.Done -> Text(
                            "Kein Songtext in den Tags und keiner bei LRCLIB.\nÜber „Tags“ lässt er sich eintragen.",
                            textAlign = TextAlign.Center, color = colors.onSurfaceVariant,
                        )
                        is Search.Imported, Search.Idle -> Text(
                            "Kein Songtext in den Tags.",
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
                imported != null -> "Aus der Datei ${imported.name}, noch nicht gespeichert"
                showFound && match != null -> buildString {
                    append("LRCLIB · ").append(match.artist).append(" – ").append(match.title)
                    append(if (match.synced.isNotBlank()) " · synchronisiert" else " · ohne Zeitmarken")
                    if (matches.size > 1) append(" · ${choice + 1}/${matches.size}")
                }
                embedded.isNullOrBlank() -> ""
                search is Search.Running -> "Aus den Tags der Datei · suche bei LRCLIB …"
                search is Search.Failed -> "Aus den Tags der Datei · LRCLIB: ${(search as Search.Failed).message}"
                search is Search.Done -> "Aus den Tags der Datei · bei LRCLIB nichts gefunden"
                else -> "Aus den Tags der Datei"
            }
            if (source.isNotEmpty()) Text(source, style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant, maxLines = 1, overflow = TextOverflow.Ellipsis)
            note?.let { Text(it, style = MaterialTheme.typography.labelSmall, color = colors.primary) }
            if (askFollow && follow == null && !spokenWork) {
                Text(
                    "Auch für die nächsten Titel ohne Songtext bei LRCLIB suchen, solange der Songtext offen ist?",
                    style = MaterialTheme.typography.bodySmall, color = colors.onSurface,
                )
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.End)) {
                    TextButton(onClick = { follow = false; askFollow = false }) { Text("Nein") }
                    TextButton(onClick = { follow = true; askFollow = false }) { Text("Ja, weitersuchen") }
                }
            }
            FlowRow(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.End), itemVerticalAlignment = Alignment.CenterVertically) {
                if (embedded != null) LyricsFileMenu(text, onImport = { importLauncher.launch(arrayOf("*/*")) }, onExport = ::export)
                if (embedded != null && search is Search.Idle) {
                    if (embedded.isNullOrBlank()) {
                        FilledTonalButton(onClick = { if (follow == null) askFollow = true; runSearch() }) { Text("Bei LRCLIB suchen") }
                    } else {
                        TextButton(onClick = ::runSearch) { Text("Online suchen") }
                    }
                }
                if (search is Search.Failed || (search is Search.Done && matches.isEmpty())) {
                    TextButton(onClick = ::runSearch) { Text("Erneut suchen") }
                }
                if (showFound && !embedded.isNullOrBlank() && search !is Search.Idle) {
                    TextButton(onClick = { search = Search.Idle }) { Text("Tags zeigen") }
                }
                if (showFound && matches.size > 1) {
                    TextButton(onClick = { choice = (choice + 1) % matches.size }) { Text("Anderer Treffer") }
                }
                if (showFound && found != null && song != null) {
                    FilledTonalButton(onClick = ::save, enabled = !saving) { Text("In Tags speichern") }
                }
            }
        }
    }

    if (confirmReplace) {
        AlertDialog(
            onDismissRequest = { confirmReplace = false },
            title = { Text("Songtext ersetzen?") },
            text = { Text("Die Datei hat schon einen Songtext. Soll er durch ${if (imported != null) "den Text aus ${imported.name}" else "den Treffer von LRCLIB"} ersetzt werden?") },
            confirmButton = { TextButton(onClick = { confirmReplace = false; requestWrite() }) { Text("Ersetzen") } },
            dismissButton = { TextButton(onClick = { confirmReplace = false }) { Text("Abbrechen") } },
        )
    }
}
