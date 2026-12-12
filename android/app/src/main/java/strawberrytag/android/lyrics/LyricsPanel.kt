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
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch
import strawberrytag.android.data.Song
import strawberrytag.android.tagging.TagIO

private sealed interface Search {
    data object Idle : Search
    data object Running : Search
    data class Done(val matches: List<LyricsMatch>) : Search
    data class Failed(val message: String) : Search
}

/**
 * Songtext zum laufenden Titel: zuerst die eingebetteten Lyrics aus den Tags, sonst ein Treffer von LRCLIB.
 * Online gesucht wird nur auf Knopfdruck. Nach der ersten Suche fragt das Panel, ob es für die folgenden
 * Titel ohne Songtext selbst suchen soll; die Antwort gilt nur, solange das Panel offen bleibt.
 * In die Datei geschrieben wird nur über „In Tags speichern“, mit Schreibfreigabe von Android;
 * vorhandener Text wird nur nach Rückfrage ersetzt.
 */
@Composable
fun LyricsPanel(
    song: Song?,
    title: String,
    artist: String,
    album: String,
    durationMs: Long,
    positionMs: Long,
    onTap: () -> Unit,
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
        embedded = song?.let { runCatching { TagIO.read(context, it).values["lyrics"] }.getOrNull() }.orEmpty()
        if (follow == true && embedded.isNullOrBlank() && (song != null || title.isNotBlank())) runSearch()
    }

    val matches = (search as? Search.Done)?.matches.orEmpty()
    val match = matches.getOrNull(choice)
    val showFound = embedded.isNullOrBlank() || search !is Search.Idle
    val text = if (showFound && match != null) match.text else embedded.orEmpty()

    val writeLauncher = rememberLauncherForActivityResult(ActivityResultContracts.StartIntentSenderForResult()) { result ->
        val m = match
        if (result.resultCode != Activity.RESULT_OK || song == null || m == null) { saving = false; return@rememberLauncherForActivityResult }
        scope.launch {
            val clean = LyricsText.forTag(m.text)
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

    val lines = remember(text) { Lrc.parse(text) }
    val listState = rememberLazyListState()
    val current = Lrc.currentLine(lines, positionMs)
    LaunchedEffect(current, text) { if (current >= 0) listState.animateScrollToItem((current - 3).coerceAtLeast(0)) }

    val colors = MaterialTheme.colorScheme
    Column(
        Modifier.fillMaxSize().clip(RoundedCornerShape(28.dp)).background(colors.surfaceContainer.copy(alpha = 0.7f)),
    ) {
        Box(Modifier.weight(1f).fillMaxWidth().clickable(onClick = onTap)) {
            when {
                embedded == null -> Unit
                lines.isEmpty() -> Column(Modifier.align(Alignment.Center).padding(24.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                    when (val s = search) {
                        Search.Running -> CircularProgressIndicator(Modifier.size(32.dp))
                        is Search.Failed -> Text("Suche bei LRCLIB fehlgeschlagen:\n${s.message}", textAlign = TextAlign.Center, color = colors.onSurfaceVariant)
                        is Search.Done -> Text(
                            "Kein Songtext in den Tags und keiner bei LRCLIB.\nÜber „Tags“ lässt er sich eintragen.",
                            textAlign = TextAlign.Center, color = colors.onSurfaceVariant,
                        )
                        Search.Idle -> Text(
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
                            modifier = Modifier.padding(vertical = 6.dp),
                        )
                    }
                }
            }
        }

        // Quelle und Aktionen.
        Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp)) {
            val source = when {
                embedded == null -> ""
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
            if (askFollow && follow == null) {
                Text(
                    "Auch für die nächsten Titel ohne Songtext bei LRCLIB suchen, solange der Songtext offen ist?",
                    style = MaterialTheme.typography.bodySmall, color = colors.onSurface,
                )
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.End)) {
                    TextButton(onClick = { follow = false; askFollow = false }) { Text("Nein") }
                    TextButton(onClick = { follow = true; askFollow = false }) { Text("Ja, weitersuchen") }
                }
            }
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.End), verticalAlignment = Alignment.CenterVertically) {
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
                if (showFound && match != null && song != null) {
                    FilledTonalButton(onClick = ::save, enabled = !saving) { Text("In Tags speichern") }
                }
            }
        }
    }

    if (confirmReplace) {
        AlertDialog(
            onDismissRequest = { confirmReplace = false },
            title = { Text("Songtext ersetzen?") },
            text = { Text("Die Datei hat schon einen Songtext. Soll er durch den Treffer von LRCLIB ersetzt werden?") },
            confirmButton = { TextButton(onClick = { confirmReplace = false; requestWrite() }) { Text("Ersetzen") } },
            dismissButton = { TextButton(onClick = { confirmReplace = false }) { Text("Abbrechen") } },
        )
    }
}
