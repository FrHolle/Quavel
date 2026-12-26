package strawberrytag.android.ui

import android.content.res.Resources
import android.widget.Toast
import androidx.annotation.StringRes
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.MoreVert
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.FilterChip
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.ListItem
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Slider
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.DialogProperties
import java.text.NumberFormat
import java.util.Locale
import kotlin.math.roundToInt
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.withContext
import strawberrytag.android.R
import strawberrytag.android.data.LibrarySnapshot
import strawberrytag.android.data.Song
import strawberrytag.android.data.formatDuration
import strawberrytag.android.resume.AppResume
import strawberrytag.android.resume.AppWorks
import strawberrytag.android.resume.MissingWork
import strawberrytag.android.resume.ResumePrompt
import strawberrytag.android.resume.ResumeRecord
import strawberrytag.android.resume.SpokenWork
import strawberrytag.android.resume.WorkKey
import strawberrytag.android.resume.WorkMarks
import strawberrytag.android.resume.WorkStatus
import strawberrytag.android.resume.toWorkInput
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.server.ServerAlbum

/** Bezeichnungen (Text-Ressourcen) der Arten für Menüs und Einstellungen. */
val workKinds = listOf(
    ResumeRecord.KIND_AUDIOBOOK to R.string.kind_audiobook,
    ResumeRecord.KIND_DRAMA to R.string.kind_drama,
    ResumeRecord.KIND_PODCAST to R.string.kind_podcast,
    WorkMarks.MUSIC to R.string.kind_music,
)

/** Hörwerke für die Listen: die der Bibliothek und angefangene, deren Dateien auf diesem Gerät fehlen. */
class ShownWorks(val works: List<ShownWork> = emptyList(), val missing: List<MissingWork> = emptyList())

/** Hörwerke der Bibliothek und die Schlüssel aller ihrer Titel, auch der Musik. */
private class LibraryWorks(val works: List<SpokenWork<Song>> = emptyList(), val keys: Set<String> = emptySet())

/** Werk mit Hörstand, wie es die Listen zeigen. */
class ShownWork(val work: SpokenWork<Song>, val status: WorkStatus) {
    fun details(resources: Resources, nowMs: Long): String = buildList {
        if (work.artist.isNotBlank() && !work.artist.equals(work.title, true)) add(work.artist)
        if (work.songs.size > 1) add(if (status.current >= 0) resources.getString(R.string.chapter_of, status.current + 1, work.songs.size) else resources.getQuantityString(R.plurals.chapters_count, work.songs.size, work.songs.size))
        add(if (status.current >= 0) resources.getString(R.string.time_left, formatDuration(work.lengthMs - status.positionMs)) else formatDuration(work.lengthMs))
        if (status.finished) add(resources.getString(R.string.work_listened))
        if (status.inProgress && status.record?.pinned == true) add(resources.getString(R.string.work_kept))
        if (status.expiresSoon(nowMs)) add(resources.getString(R.string.work_stale))
    }.joinToString(" · ")
}

/** Alle Hörwerke der Bibliothek mit ihrem Stand; folgt der Bibliothek, den Einstellungen und der Wiedergabe. */
@Composable
fun rememberSpokenWorks(snapshot: LibrarySnapshot): ShownWorks {
    val context = LocalContext.current
    val store = remember { AppResume.store(context) }
    val resolver by AppWorks.resolver.collectAsState()
    val changes by store.changes.collectAsState()
    val library by produceState(LibraryWorks(), snapshot, resolver) {
        value = withContext(Dispatchers.Default) {
            LibraryWorks(
                SpokenWork.fromSongs(snapshot.songs, resolver) { it.toWorkInput(it.isPodcast, it.isAudiobook) },
                MissingWork.keysOf(snapshot.songs.map { it.toWorkInput(it.isPodcast, it.isAudiobook) }),
            )
        }
    }
    return remember(library, changes) {
        val records = store.records()
        val now = System.currentTimeMillis()
        ShownWorks(
            works = library.works.map { ShownWork(it, it.status(records, now)) },
            // Solange die Bibliothek nicht geladen ist, würde sonst jedes Werk als fehlend gelten.
            missing = if (library.keys.isEmpty()) emptyList() else MissingWork.fromRecords(records, library.works.map { it.info }, library.keys, now),
        )
    }
}

/** Angefangene Werke, zuletzt gehörte zuerst; Werke, deren Dateien fehlen, stehen in [ShownWorks.missing]. */
fun List<ShownWork>.inProgress(): List<ShownWork> =
    filter { it.status.current >= 0 }.sortedWith { a, b -> ResumeRecord.compareClock(b.status.record!!.t, a.status.record!!.t) }

private fun continueWork(shown: ShownWork, actions: LibraryActions) {
    val index = shown.status.current
    if (index >= 0) actions.playWork(shown.work.songs, index, shown.status.resumeMs(System.currentTimeMillis()))
    else actions.playWork(shown.work.songs, 0, 0)
}

/** Zeile „Weiterhören“ oben in der Bibliothek. */
@Composable
fun ContinueRow(works: List<ShownWork>, actions: LibraryActions) {
    val open = remember(works) { works.inProgress() }
    if (open.isEmpty()) return
    Column(Modifier.padding(bottom = 8.dp)) {
        Text(stringResource(R.string.continue_listening), Modifier.padding(horizontal = 8.dp, vertical = 4.dp), style = MaterialTheme.typography.titleSmall, color = MaterialTheme.colorScheme.primary)
        LazyRow(horizontalArrangement = Arrangement.spacedBy(8.dp), contentPadding = PaddingValues(horizontal = 8.dp)) {
            items(open, key = { it.work.info.work }) { shown ->
                Surface(
                    onClick = { continueWork(shown, actions) },
                    shape = RoundedCornerShape(18.dp), color = MaterialTheme.colorScheme.surfaceContainerHigh, modifier = Modifier.width(260.dp),
                ) {
                    Row(Modifier.padding(8.dp), verticalAlignment = Alignment.CenterVertically) {
                        ArtworkImage(shown.work.songs.first().uri, Modifier.size(56.dp), RoundedCornerShape(12.dp), sizePx = 168)
                        Spacer(Modifier.width(10.dp))
                        Column(Modifier.weight(1f)) {
                            Text(shown.work.title, maxLines = 1, overflow = TextOverflow.Ellipsis, fontWeight = FontWeight.SemiBold)
                            Text(
                                stringResource(R.string.time_left, formatDuration(shown.work.lengthMs - shown.status.positionMs)), maxLines = 1,
                                style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
                            )
                            WorkProgress(shown)
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun WorkProgress(shown: ShownWork) {
    if (shown.status.current < 0 || shown.work.lengthMs <= 0) return
    Spacer(Modifier.height(4.dp))
    LinearProgressIndicator(
        progress = { (shown.status.positionMs.toFloat() / shown.work.lengthMs).coerceIn(0f, 1f) },
        modifier = Modifier.fillMaxWidth().height(3.dp), gapSize = 0.dp, drawStopIndicator = {},
    )
}

/** Reiter „Hörwerke“: oben „Weiterhören“, auch mit Werken ohne Dateien, darunter alle Hörbücher, Hörspiele und Podcasts. */
@Composable
fun SpokenWorksTab(all: ShownWorks, query: String, padding: PaddingValues, actions: LibraryActions) {
    val shown = all.works.filter { query.isEmpty() || it.work.title.contains(query, true) || it.work.artist.contains(query, true) }
    val missing = all.missing.filter { query.isEmpty() || it.title.contains(query, true) || it.artist.contains(query, true) }
    val open = remember(shown) { shown.inProgress() }
    LazyColumn(Modifier.fillMaxSize(), contentPadding = padding) {
        if (shown.isEmpty() && missing.isEmpty()) item {
            Text(
                if (query.isNotEmpty()) stringResource(R.string.works_nothing_found)
                else stringResource(R.string.works_empty),
                Modifier.padding(16.dp), color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        continueSection(open, missing, actions)
        section(R.string.audiobooks, "book", shown.filter { it.work.info.kind == ResumeRecord.KIND_AUDIOBOOK }, actions)
        section(R.string.dramas, "drama", shown.filter { it.work.info.kind == ResumeRecord.KIND_DRAMA }, actions)
        section(R.string.podcasts, "podcast", shown.filter { it.work.info.kind == ResumeRecord.KIND_PODCAST }, actions)
    }
}

private fun LazyListScope.sectionTitle(@StringRes title: Int, key: String) = item(key) {
    Text(stringResource(title), Modifier.padding(start = 12.dp, top = 12.dp, bottom = 4.dp), style = MaterialTheme.typography.titleSmall, color = MaterialTheme.colorScheme.primary)
}

/** Vorhandene und fehlende Werke gemeinsam, zuletzt gehörte zuerst wie am Desktop. */
private fun LazyListScope.continueSection(open: List<ShownWork>, missing: List<MissingWork>, actions: LibraryActions) {
    if (open.isEmpty() && missing.isEmpty()) return
    sectionTitle(R.string.continue_listening, "open")
    val rows: List<Pair<ResumeRecord, ShownWork?>> = open.map { it.status.record!! to it } + missing.map { it.record to null }
    val missingByWork = missing.associateBy { it.record.work }
    items(rows.sortedWith { a, b -> ResumeRecord.compareClock(b.first.t, a.first.t) }, key = { (record, shown) -> if (shown != null) "open-${shown.work.info.work}" else "missing-${record.work}" }) { (record, shown) ->
        if (shown != null) WorkRow(shown, actions) else MissingWorkRow(missingByWork.getValue(record.work))
    }
}

private fun LazyListScope.section(@StringRes title: Int, key: String, works: List<ShownWork>, actions: LibraryActions) {
    if (works.isEmpty()) return
    sectionTitle(title, key)
    items(works, key = { "$key-${it.work.info.work}" }) { WorkRow(it, actions) }
}

@OptIn(ExperimentalFoundationApi::class)
@Composable
private fun WorkRow(shown: ShownWork, actions: LibraryActions) {
    var menu by remember { mutableStateOf(false) }
    Row(
        Modifier.fillMaxWidth().combinedClickable(onClick = { continueWork(shown, actions) }, onLongClick = { menu = true }).padding(start = 12.dp, top = 6.dp, bottom = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        ArtworkImage(shown.work.songs.first().uri, Modifier.size(56.dp), RoundedCornerShape(12.dp), sizePx = 168)
        Spacer(Modifier.width(12.dp))
        Column(Modifier.weight(1f)) {
            Text(shown.work.title, maxLines = 1, overflow = TextOverflow.Ellipsis, fontWeight = FontWeight.Medium)
            Text(
                shown.details(LocalResources.current, System.currentTimeMillis()), maxLines = 2, overflow = TextOverflow.Ellipsis,
                style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            WorkProgress(shown)
        }
        Box {
            IconButton(onClick = { menu = true }) { Icon(Icons.Rounded.MoreVert, stringResource(R.string.more)) }
            DropdownMenu(menu, { menu = false }) { WorkMenu(shown, actions) { menu = false } }
        }
    }
}

/** Angefangenes Werk, dessen Dateien fehlen: ausgegraut, mit Cover vom eigenen Server, wenn es das Album dort gibt. */
@OptIn(ExperimentalFoundationApi::class)
@Composable
private fun MissingWorkRow(missing: MissingWork) {
    val context = LocalContext.current
    val resources = LocalResources.current
    val store = remember { AppResume.store(context) }
    val album by produceState<ServerAlbum?>(null, missing.album, missing.artist) { value = ServerAccess.findAlbum(missing.album, missing.artist) }
    val title = album?.name?.takeIf { missing.title == missing.album } ?: missing.title.replaceFirstChar { it.titlecase() }
    val artist = album?.artist?.takeIf { it.isNotBlank() } ?: capitalizeWords(missing.artist)
    val color = MaterialTheme.colorScheme.onSurfaceVariant.copy(alpha = 0.7f)
    var menu by remember { mutableStateOf(false) }

    fun setState(state: String) {
        menu = false
        store.setLocal(missing.record.copy(state = state), commit = true)
    }

    Row(
        Modifier.fillMaxWidth().combinedClickable(
            onClick = { Toast.makeText(context, resources.getString(R.string.work_files_missing), Toast.LENGTH_SHORT).show() },
            onLongClick = { menu = true },
        ).padding(start = 12.dp, top = 6.dp, bottom = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        ArtworkImage(album?.coverArt?.let(ServerAccess::coverUri), Modifier.size(56.dp), RoundedCornerShape(12.dp), sizePx = 168, gray = true)
        Spacer(Modifier.width(12.dp))
        Column(Modifier.weight(1f)) {
            Text(title, maxLines = 1, overflow = TextOverflow.Ellipsis, fontWeight = FontWeight.Medium, color = color)
            val position = formatDuration(missing.record.posMs)
            Text(
                listOf(artist, if (missing.chapter > 0) stringResource(R.string.chapter_at, missing.chapter, position) else stringResource(R.string.position_at, position), stringResource(R.string.not_on_device))
                    .filter { it.isNotBlank() }.joinToString(" · "),
                maxLines = 2, overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.bodySmall, color = color,
            )
        }
        Box {
            IconButton(onClick = { menu = true }) { Icon(Icons.Rounded.MoreVert, stringResource(R.string.more)) }
            DropdownMenu(menu, { menu = false }) {
                DropdownMenuItem(text = { Text(stringResource(R.string.mark_listened)) }, onClick = { setState(ResumeRecord.STATE_FINISHED) })
                DropdownMenuItem(text = { Text(stringResource(R.string.delete_position)) }, onClick = { setState(ResumeRecord.STATE_REMOVED) })
            }
        }
    }
}

private fun capitalizeWords(text: String) = text.split(' ').joinToString(" ") { word -> word.replaceFirstChar { it.titlecase() } }

@Composable
private fun WorkMenu(shown: ShownWork, actions: LibraryActions, close: () -> Unit) {
    val context = LocalContext.current
    val store = remember { AppResume.store(context) }
    val work = shown.work
    val status = shown.status
    val record = status.record

    @Composable
    fun entry(text: String, onClick: () -> Unit) = DropdownMenuItem(text = { Text(text) }, onClick = { close(); onClick() })

    fun setState(state: String) {
        val base = record ?: ResumeRecord(work.info.work, work.info.kind, work.info.track, workAlt = work.info.workAlt, trackAlt = work.info.trackAlt)
        store.setLocal(base.copy(state = state), commit = true)
    }

    entry(if (status.current >= 0) stringResource(R.string.continue_listening) else stringResource(R.string.play)) { continueWork(shown, actions) }
    if (status.current >= 0 && record != null) {
        entry(stringResource(R.string.from_start)) { actions.playWork(work.songs, 0, 0) }
        val previous = store.previous(record.work)
        val index = previous?.let(work::indexOf) ?: -1
        if (previous != null && index >= 0) {
            // Die verlassene Stelle wird dabei zur vorherigen, es geht also auch wieder hin.
            entry(stringResource(R.string.back_to_chapter, index + 1, formatDuration(previous.posMs))) { actions.playWork(work.songs, index, previous.posMs) }
        }
        entry(if (record.pinned) stringResource(R.string.work_unkeep) else stringResource(R.string.work_keep)) { store.setLocal(record.copy(pinned = !record.pinned), commit = true) }
    }
    if (!status.finished) entry(stringResource(R.string.mark_listened)) { setState(ResumeRecord.STATE_FINISHED) }
    if (status.inProgress || status.finished) entry(stringResource(R.string.delete_position)) { setState(ResumeRecord.STATE_REMOVED) }
    entry(stringResource(R.string.treat_as_music)) { markAlbums(context, work.songs, WorkMarks.MUSIC) }
}

/** Ordnet die Alben der Titel von Hand zu; leer = wieder automatisch nach dem Genre. */
fun markAlbums(context: android.content.Context, songs: List<Song>, mark: String) {
    val keys = songs.map { WorkKey.albumKey(it.toWorkInput()) }.toSet()
    AppWorks.setMarks(context, keys.fold(AppWorks.marks(context)) { marks, key -> marks.withAlbum(key, mark) })
}

/** Einträge „Behandeln als …“ für die Album- oder Ordnerseite. */
@Composable
fun TreatAsMenu(expanded: Boolean, selected: String, onDismiss: () -> Unit, onPick: (String) -> Unit) {
    DropdownMenu(expanded, onDismiss) {
        (listOf("" to R.string.treat_automatic) + workKinds).forEach { (mark, label) ->
            DropdownMenuItem(
                text = { Text(stringResource(label), fontWeight = if (mark == selected) FontWeight.Bold else FontWeight.Normal) },
                onClick = { onDismiss(); onPick(mark) },
            )
        }
    }
}

/** Zeigt, wie das Album oder der Ordner behandelt wird, und lässt es ändern. */
@Composable
fun TreatAsButton(songs: List<Song>, folder: String?) {
    val context = LocalContext.current
    val resolver by AppWorks.resolver.collectAsState()
    val selected = remember(resolver, songs, folder) {
        val marks = AppWorks.marks(context)
        if (folder != null) marks.folders[folder.trimEnd('/')].orEmpty() else marks.albums[WorkKey.albumKey(songs.first().toWorkInput())].orEmpty()
    }
    var menu by remember { mutableStateOf(false) }
    Box {
        TextButton(onClick = { menu = true }) {
            Text(stringResource(R.string.treat_as, stringResource(workKinds.firstOrNull { it.first == selected }?.second ?: R.string.treat_as_automatic)))
        }
        TreatAsMenu(menu, selected, { menu = false }) { mark ->
            if (folder != null) AppWorks.setMarks(context, AppWorks.marks(context).withFolder(folder, mark)) else markAlbums(context, songs, mark)
        }
    }
}

/** „Weiter bei 1:23:45?“ mit Countdown; ohne Antwort geht es an der gemerkten Stelle weiter. */
@Composable
fun ResumePromptCard(prompt: ResumePrompt, modifier: Modifier = Modifier) {
    var now by remember(prompt) { mutableLongStateOf(System.currentTimeMillis()) }
    LaunchedEffect(prompt) { while (isActive) { delay(200); now = System.currentTimeMillis() } }
    val seconds = ((prompt.endsAtMs - now + 999) / 1000).coerceAtLeast(0)
    Surface(
        modifier.fillMaxWidth().padding(horizontal = 10.dp), shape = RoundedCornerShape(22.dp),
        color = MaterialTheme.colorScheme.primaryContainer, tonalElevation = 6.dp, shadowElevation = 8.dp,
    ) {
        Column(Modifier.padding(16.dp)) {
            Text(stringResource(R.string.continue_at, formatDuration(prompt.positionMs)), style = MaterialTheme.typography.titleMedium)
            Text(
                listOf(prompt.workTitle, prompt.trackTitle).filter { it.isNotBlank() }.distinct().joinToString(" · "),
                maxLines = 2, overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.bodySmall,
            )
            Row(Modifier.padding(top = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Button(onClick = prompt.onContinue) { Text(stringResource(R.string.continue_countdown, seconds)) }
                TextButton(onClick = prompt.onRestart) { Text(stringResource(R.string.from_start)) }
            }
        }
    }
}

/** Stufen der Geschwindigkeit, dieselben wie am Desktop: unter 1 feiner, zum Üben und Mitschreiben. */
val SPEEDS = listOf(0.25f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1f, 1.25f, 1.5f, 2f)

/** Zeigt, dass Musik nicht in normaler Geschwindigkeit läuft; ein Tipp stellt sie zurück. */
@Composable
fun SpeedReset(speed: Float, onReset: () -> Unit, modifier: Modifier = Modifier) {
    val colors = MaterialTheme.colorScheme
    Row(
        modifier.clip(RoundedCornerShape(12.dp)).background(colors.tertiaryContainer)
            .clickable(onClickLabel = stringResource(R.string.speed_reset), role = Role.Button, onClick = onReset)
            .padding(horizontal = 10.dp, vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(formatSpeed(speed), style = MaterialTheme.typography.labelMedium, color = colors.onTertiaryContainer, maxLines = 1)
        Spacer(Modifier.width(4.dp))
        Icon(Icons.Rounded.Close, null, Modifier.size(14.dp), tint = colors.onTertiaryContainer)
    }
}

/** Höhe von [SpeedReset] bei der eingestellten Schriftgröße. */
@Composable
fun speedResetHeight(): Dp = with(LocalDensity.current) { MaterialTheme.typography.labelMedium.lineHeight.toDp() } + 8.dp

fun formatSpeed(speed: Float, locale: Locale = Locale.getDefault()): String =
    NumberFormat.getNumberInstance(locale).apply { maximumFractionDigits = 2 }.format(speed) + "×"

/** Geschwindigkeit des laufenden Hörwerks, wird pro Werk gemerkt. */
@Composable
fun SpeedDialog(speed: Float, music: Boolean, onChange: (Float) -> Unit, onDismiss: () -> Unit) {
    var value by remember { mutableFloatStateOf(speed) }
    fun set(newValue: Float) { value = newValue; onChange(newValue) }
    AlertDialog(
        onDismissRequest = onDismiss,
        // Im Querformat breiter als üblich, sonst passt der Hinweis nicht mehr in die Höhe.
        properties = DialogProperties(usePlatformDefaultWidth = !rememberCompactHeight()),
        confirmButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.done)) } },
        title = { Text(stringResource(R.string.speed_title, formatSpeed(value))) },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState())) {
                if (!music) Slider(value, { value = (it * 20).roundToInt() / 20f }, valueRange = 0.25f..3f, onValueChangeFinished = { onChange(value) })
                FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    SPEEDS.forEach { FilterChip(selected = value == it, onClick = { set(it) }, label = { Text(formatSpeed(it)) }) }
                }
                Text(
                    stringResource(if (music) R.string.speed_hint_music else R.string.speed_hint), Modifier.padding(top = 8.dp),
                    style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        },
    )
}

/** Einstellungen > Hörwerke. */
@Composable
fun SpokenWorksSettings(snapshot: LibrarySnapshot, onClose: () -> Unit) {
    val context = LocalContext.current
    // Nach jeder Änderung der Erkennung gibt es einen neuen Resolver; daran hängen die angezeigten Markierungen.
    val resolver by AppWorks.resolver.collectAsState()
    val marks = remember(resolver) { AppWorks.marks(context) }
    var genres by remember { mutableStateOf(AppWorks.genres(context).joinToString("\n")) }
    var pickFolder by remember { mutableStateOf(false) }

    fun saveGenres(text: String) {
        genres = text
        AppWorks.setGenres(context, text.split('\n').map { it.trim() }.filter { it.isNotEmpty() }.distinctBy { it.lowercase() })
    }

    Column(Modifier.fillMaxSize().statusBarsPadding().verticalScroll(rememberScrollState()).padding(bottom = 24.dp)) {
        Row(Modifier.padding(start = 4.dp, end = 16.dp, top = 8.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = onClose) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, stringResource(R.string.back)) }
            Text(stringResource(R.string.spoken_word), style = MaterialTheme.typography.headlineSmall)
        }
        SwitchRow(stringResource(R.string.remember_positions), stringResource(R.string.remember_positions_hint), AppResume.enabled(context)) {
            AppResume.setEnabled(context, it)
        }
        SwitchRow(stringResource(R.string.ask_before_resume), stringResource(R.string.ask_before_resume_hint), AppResume.askBeforeResume(context)) {
            AppResume.setAskBeforeResume(context, it)
        }
        SwitchRow(stringResource(R.string.music_normal_speed), stringResource(R.string.music_normal_speed_hint), AppResume.musicNormalSpeed(context)) {
            AppResume.setMusicNormalSpeed(context, it)
        }

        Section(stringResource(R.string.tab_genres))
        Hint(stringResource(R.string.genres_hint))
        OutlinedTextField(genres, ::saveGenres, Modifier.fillMaxWidth().padding(horizontal = 20.dp, vertical = 8.dp), minLines = 4, maxLines = 10)
        TextButton(onClick = { saveGenres(WorkKey.DEFAULT_GENRES.joinToString("\n")) }, Modifier.padding(horizontal = 12.dp)) { Text(stringResource(R.string.genres_restore)) }

        Section(stringResource(R.string.tab_folders))
        Hint(stringResource(R.string.folders_hint))
        marks.folders.toSortedMap().forEach { (folder, mark) ->
            MarkRow(folder, mark) { AppWorks.setMarks(context, marks.withFolder(folder, it)) }
        }
        TextButton(onClick = { pickFolder = true }, Modifier.padding(horizontal = 12.dp)) { Text(stringResource(R.string.folder_add)) }

        if (marks.albums.isNotEmpty()) {
            Section(stringResource(R.string.tab_albums))
            Hint(stringResource(R.string.albums_hint))
            marks.albums.toSortedMap().forEach { (album, mark) ->
                MarkRow(album.substringAfter(':').replace("|", " – "), mark) { AppWorks.setMarks(context, marks.withAlbum(album, it)) }
            }
        }

        Section(stringResource(R.string.expiry_title))
        Hint(stringResource(R.string.expiry_hint))
        workKinds.filter { it.first != WorkMarks.MUSIC }.forEach { (kind, label) ->
            var days by remember { mutableStateOf(ResumeRecord.expiryDays(kind).toString()) }
            OutlinedTextField(
                days,
                { text ->
                    days = text.filter { it.isDigit() }.take(4)
                    days.toIntOrNull()?.let { AppResume.setExpiryDays(context, kind, it) }
                },
                Modifier.fillMaxWidth().padding(horizontal = 20.dp, vertical = 4.dp), label = { Text(stringResource(R.string.expiry_days, stringResource(label))) }, singleLine = true,
                keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
            )
        }
    }

    if (pickFolder) {
        // Auch übergeordnete Ordner anbieten, damit ein Eintrag alle Hörbücher darunter abdeckt.
        val folders = remember(snapshot) {
            snapshot.folders.flatMap { g -> generateSequence(g.name) { it.substringBeforeLast('/', "").ifEmpty { null } } }.filter { it.isNotBlank() }.toSortedSet().toList()
        }
        AlertDialog(
            onDismissRequest = { pickFolder = false },
            confirmButton = { TextButton(onClick = { pickFolder = false }) { Text(stringResource(R.string.cancel)) } },
            title = { Text(stringResource(R.string.folder_as_audiobook)) },
            text = {
                LazyColumn(Modifier.height(360.dp)) {
                    items(folders) { folder ->
                        Text(
                            folder,
                            Modifier.fillMaxWidth().clickable {
                                pickFolder = false
                                AppWorks.setMarks(context, marks.withFolder(folder, ResumeRecord.KIND_AUDIOBOOK))
                            }.padding(vertical = 10.dp),
                        )
                    }
                }
            },
        )
    }
}

@Composable
private fun Hint(text: String) =
    Text(text, Modifier.padding(horizontal = 20.dp), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)

@Composable
private fun MarkRow(name: String, mark: String, onChange: (String) -> Unit) {
    var menu by remember { mutableStateOf(false) }
    ListItem(
        headlineContent = { Text(name) },
        supportingContent = {
            Text(workKinds.firstOrNull { it.first == mark }?.second?.let { stringResource(it) }.orEmpty(), color = MaterialTheme.colorScheme.primary)
            DropdownMenu(menu, { menu = false }) {
                workKinds.forEach { (kind, label) -> DropdownMenuItem(text = { Text(stringResource(label)) }, onClick = { menu = false; onChange(kind) }) }
            }
        },
        trailingContent = { IconButton(onClick = { onChange("") }) { Icon(Icons.Rounded.Close, stringResource(R.string.remove)) } },
        modifier = Modifier.clickable { menu = true },
    )
}
