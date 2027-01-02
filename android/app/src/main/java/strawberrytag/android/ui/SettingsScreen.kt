package strawberrytag.android.ui

import android.provider.DocumentsContract
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.annotation.StringRes
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.automirrored.rounded.KeyboardArrowRight
import androidx.compose.material.icons.automirrored.rounded.VolumeUp
import androidx.compose.material.icons.rounded.Dns
import androidx.compose.material.icons.rounded.FileDownload
import androidx.compose.material.icons.rounded.FileUpload
import androidx.compose.material.icons.rounded.Headphones
import androidx.compose.material.icons.rounded.History
import androidx.compose.material.icons.rounded.ImportExport
import androidx.compose.material.icons.rounded.Info
import androidx.compose.material.icons.rounded.Palette
import androidx.compose.material.icons.rounded.Podcasts
import androidx.compose.material.icons.rounded.Sync
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.RadioButton
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import androidx.core.net.toUri
import java.time.LocalDate
import kotlinx.coroutines.launch
import strawberrytag.android.BuildConfig
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.analyzer.AnalyzerStyle
import strawberrytag.android.data.AlbumFolder
import strawberrytag.android.data.AppChangelog
import strawberrytag.android.data.AppLibrary
import strawberrytag.android.data.SettingsTransfer
import strawberrytag.android.playback.ReplayGainMode
import strawberrytag.android.playback.ReplayGainSettings
import strawberrytag.android.radio.RadioSettings
import strawberrytag.android.radio.RadioStore
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.sync.AppSync
import strawberrytag.android.text
import strawberrytag.android.ui.theme.ThemeMode
import strawberrytag.android.uiText

/** Seiten der Einstellungen; [Overview] führt zu den anderen. */
enum class SettingsPage(@get:StringRes val title: Int) {
    Overview(R.string.settings), Appearance(R.string.settings_appearance), Playback(R.string.settings_playback),
    Streaming(R.string.radio_settings_streaming), Transfer(R.string.transfer_section), Permissions(R.string.settings_about),
    Changelog(R.string.settings_changelog),
}

/** Einstellungen der App: eine kurze Übersicht mit dem jeweiligen Stand, alles Weitere auf eigenen Seiten. */
@Composable
fun SettingsScreen(
    page: SettingsPage,
    onPage: (SettingsPage) -> Unit,
    serverEnabled: Boolean,
    onClose: () -> Unit,
    onOpenServer: () -> Unit,
    onOpenSync: () -> Unit,
    onOpenSpokenWorks: () -> Unit,
    theme: ThemeMode,
    onThemeChange: (ThemeMode) -> Unit,
    coverColors: Boolean,
    onCoverColorsChange: (Boolean) -> Unit,
    spinningDisc: Boolean,
    onSpinningDiscChange: (Boolean) -> Unit,
    lockScreenPlayer: Boolean,
    onLockScreenPlayerChange: (Boolean) -> Unit,
    coverAnalyzer: AnalyzerStyle,
    onCoverAnalyzerChange: (AnalyzerStyle) -> Unit,
    onSettingsImported: () -> Unit,
) {
    // Jede Seite hat ihre eigene Scrollstelle, die Übersicht behält ihre beim Zurückkehren.
    val scroll = SettingsPage.entries.associateWith { rememberScrollState() }
    Column(Modifier.fillMaxSize().statusBarsPadding().verticalScroll(scroll.getValue(page)).padding(bottom = 24.dp)) {
        Row(Modifier.padding(start = 4.dp, end = 16.dp, top = 8.dp, bottom = 8.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = { if (page == SettingsPage.Overview) onClose() else onPage(SettingsPage.Overview) }) {
                Icon(Icons.AutoMirrored.Rounded.ArrowBack, stringResource(R.string.back))
            }
            Text(stringResource(page.title), style = MaterialTheme.typography.headlineSmall)
        }
        when (page) {
            SettingsPage.Overview -> Overview(serverEnabled, theme, onPage, onOpenSync, onOpenSpokenWorks)
            SettingsPage.Appearance -> {
                Section(stringResource(R.string.settings_theme))
                ThemeRow(theme, onThemeChange)
                Section(stringResource(R.string.settings_cover))
                SwitchRow(stringResource(R.string.cover_colors), stringResource(R.string.cover_colors_hint), coverColors, 0, 4, onCoverColorsChange)
                SwitchRow(stringResource(R.string.settings_spinning), stringResource(R.string.settings_spinning_hint), spinningDisc, 1, 4, onSpinningDiscChange)
                AnalyzerRow(coverAnalyzer, onCoverAnalyzerChange, 2, 4)
                CoverFolderRow(3, 4)
                Section(stringResource(R.string.settings_lock_screen))
                SwitchRow(stringResource(R.string.settings_lock_player), stringResource(R.string.settings_lock_player_hint), lockScreenPlayer, onChange = onLockScreenPlayerChange)
            }
            SettingsPage.Playback -> ReplayGainRows()
            SettingsPage.Streaming -> StreamingPage(serverEnabled, onOpenServer)
            SettingsPage.Transfer -> TransferSection(onSettingsImported)
            SettingsPage.Permissions -> {
                GroupedRow("Quavel", stringResource(R.string.version, BuildConfig.VERSION_NAME))
                Section(stringResource(R.string.permissions))
                SettingsHint(stringResource(R.string.permissions_hint))
                PERMISSIONS.forEachIndexed { i, (name, purpose) -> GroupedRow(stringResource(name), stringResource(purpose), i, PERMISSIONS.size) }
            }
            SettingsPage.Changelog -> ChangelogPage()
        }
    }
}

@Composable
private fun Overview(serverEnabled: Boolean, theme: ThemeMode, onPage: (SettingsPage) -> Unit, onOpenSync: () -> Unit, onOpenSpokenWorks: () -> Unit) {
    val gain = ReplayGainSettings.mode
    val sync by AppSync.state.collectAsState()
    PageRow(Icons.Rounded.Palette, R.string.settings_appearance, stringResource(themeName(theme)), 0, 2) { onPage(SettingsPage.Appearance) }
    PageRow(
        Icons.AutoMirrored.Rounded.VolumeUp, R.string.settings_playback,
        stringResource(R.string.settings_replay_gain_state, stringResource(gainName(gain))), 1, 2,
    ) { onPage(SettingsPage.Playback) }
    Spacer(Modifier.height(16.dp))
    PageRow(Icons.Rounded.Headphones, R.string.spoken_word, stringResource(R.string.settings_spoken_hint), 0, 2, onOpenSpokenWorks)
    PageRow(Icons.Rounded.Sync, R.string.settings_sync, stringResource(if (sync.status != AppSync.Status.OFF) R.string.on else R.string.off), 1, 2, onOpenSync)
    Spacer(Modifier.height(16.dp))
    PageRow(
        Icons.Rounded.Podcasts, R.string.radio_settings_streaming, stringResource(R.string.radio_settings_server_state, serverState(serverEnabled)), 0, 3,
    ) { onPage(SettingsPage.Streaming) }
    PageRow(Icons.Rounded.ImportExport, R.string.transfer_section, stringResource(R.string.settings_transfer_hint), 1, 3) { onPage(SettingsPage.Transfer) }
    PageRow(Icons.Rounded.Info, R.string.settings_about, stringResource(R.string.version, BuildConfig.VERSION_NAME), 2, 3) { onPage(SettingsPage.Permissions) }
    Spacer(Modifier.height(16.dp))
    PageRow(Icons.Rounded.History, R.string.settings_changelog, stringResource(R.string.settings_changelog_hint), 0, 1) { onPage(SettingsPage.Changelog) }
}

@Composable
private fun PageRow(icon: ImageVector, @StringRes title: Int, state: String, index: Int, count: Int, onClick: () -> Unit) = GroupedRow(
    stringResource(title), state, index, count, onClick,
    leading = { Icon(icon, null) },
    trailing = { Icon(Icons.AutoMirrored.Rounded.KeyboardArrowRight, null) },
)

@Composable
private fun SettingsHint(text: String) = Text(
    text, Modifier.padding(horizontal = 20.dp, vertical = 4.dp),
    style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
)

/** Was sich je Version geändert hat; für Screenreader ist jede Version eine Überschrift. */
@Composable
private fun ChangelogPage() {
    val resources = LocalResources.current
    val changes = remember(resources) { AppChangelog.parse(resources.openRawResource(R.raw.changelog).use { it.readBytes().decodeToString() }) }
    changes.forEach { change ->
        // Das Motto steht über der Version und gehört mit ihr zu einer Überschrift.
        Column(Modifier.padding(start = 20.dp, end = 20.dp, top = 20.dp, bottom = 4.dp).semantics(mergeDescendants = true) { heading() }) {
            change.headline?.let { Text(it, style = MaterialTheme.typography.titleLarge) }
            Text(
                stringResource(R.string.changelog_version, change.version, change.date),
                style = MaterialTheme.typography.titleMedium, color = MaterialTheme.colorScheme.primary,
            )
        }
        change.sections.forEach { section ->
            section.title?.let {
                Text(
                    it, Modifier.padding(start = 20.dp, end = 20.dp, top = 8.dp, bottom = 2.dp).semantics { heading() },
                    style = MaterialTheme.typography.titleSmall,
                )
            }
            section.points.forEach { point ->
                Row(Modifier.padding(horizontal = 20.dp, vertical = 3.dp)) {
                    Text("•", Modifier.padding(end = 10.dp).clearAndSetSemantics {})
                    Text(point, style = MaterialTheme.typography.bodyMedium)
                }
            }
        }
    }
}

@Composable
private fun serverState(enabled: Boolean): String {
    val host = remember(enabled) { if (enabled) runCatching { ServerAccess.credentials().url.toUri().host }.getOrNull().orEmpty() else "" }
    return if (enabled) stringResource(R.string.server_connected_to, host) else stringResource(R.string.off)
}

/** Alles, was übers Netz kommt: eigener Server und Webradio. */
@Composable
private fun StreamingPage(serverEnabled: Boolean, onOpenServer: () -> Unit) {
    val context = LocalContext.current
    Section(stringResource(R.string.own_server))
    ServerRows(serverEnabled, onOpenServer)
    Section(stringResource(R.string.radio_title))
    SettingsHint(stringResource(R.string.radio_settings_hint))
    SwitchRow(stringResource(R.string.radio_settings_report), stringResource(R.string.radio_settings_report_hint), RadioSettings.reportStarts(context)) {
        RadioSettings.setReportStarts(context, it)
    }
}

@Composable
private fun ServerRows(enabled: Boolean, onOpenServer: () -> Unit) {
    SettingsHint(stringResource(R.string.server_hint))
    PageRow(Icons.Rounded.Dns, R.string.server_set_up, serverState(enabled), 0, 1, onOpenServer)
    // Ohne Server haben die übrigen Einstellungen keine Wirkung.
    if (!enabled) return
    Section(stringResource(R.string.quality))
    SettingsHint(stringResource(R.string.quality_hint))
    QualityRow(stringResource(R.string.quality_wifi), ServerAccess.qualityWifi) { ServerAccess.qualityWifi = it }
    QualityRow(stringResource(R.string.quality_mobile), ServerAccess.qualityMobile) { ServerAccess.qualityMobile = it }
    SettingsHint(stringResource(R.string.quality_permission))
    Spacer(Modifier.height(16.dp))
    SwitchRow(stringResource(R.string.scrobble), stringResource(R.string.scrobble_hint), ServerAccess.scrobble) { ServerAccess.scrobble = it }
}

/** Einstellungen in eine Datei speichern und nach Rückfrage aus einer Datei übernehmen. */
@Composable
private fun TransferSection(onImported: () -> Unit) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var pending by remember { mutableStateOf<SettingsTransfer.Content?>(null) }
    var message by remember { mutableStateOf<UiText?>(null) }
    var failed by remember { mutableStateOf(false) }
    val stations by remember { RadioStore.get(context) }.stations.collectAsState()
    var askStations by rememberSaveable { mutableStateOf(false) }
    var withStations by rememberSaveable { mutableStateOf(false) }

    val exporter = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/json")) { uri ->
        if (uri == null) return@rememberLauncherForActivityResult
        scope.launch {
            runCatching { SettingsTransfer.export(context, uri, withStations) }
                .onSuccess { failed = false; message = UiText.Res(R.string.transfer_exported) }
                .onFailure { failed = true; message = UiText.Res(R.string.transfer_export_failed, it.uiText()) }
        }
    }
    // Alle Dateien: Viele Speicher kennen den Typ von JSON-Dateien nicht. Der Inhalt wird geprüft.
    val importer = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri == null) return@rememberLauncherForActivityResult
        scope.launch {
            runCatching { SettingsTransfer.read(context, uri) }
                .onSuccess { message = null; pending = it }
                .onFailure { failed = true; message = UiText.Res(R.string.transfer_import_failed, it.uiText()) }
        }
    }

    fun export(stations: Boolean) {
        askStations = false
        withStations = stations
        exporter.launch("quavel-android-${LocalDate.now()}.json")
    }
    if (askStations) AlertDialog(
        onDismissRequest = { askStations = false },
        title = { Text(stringResource(R.string.radio_backup_title)) },
        text = { Text(stringResource(R.string.radio_backup_text)) },
        confirmButton = { TextButton(onClick = { export(true) }) { Text(stringResource(R.string.radio_backup_with)) } },
        dismissButton = { TextButton(onClick = { export(false) }) { Text(stringResource(R.string.radio_backup_without)) } },
    )
    SettingsHint(stringResource(R.string.transfer_hint))
    SettingsHint(stringResource(R.string.radio_backup_hint))
    GroupedRow(
        stringResource(R.string.transfer_export), stringResource(R.string.transfer_export_hint), 0, 2,
        onClick = { if (stations.saved.isEmpty()) export(false) else askStations = true },
        leading = { Icon(Icons.Rounded.FileUpload, null) },
    )
    GroupedRow(
        stringResource(R.string.transfer_import), stringResource(R.string.transfer_import_hint), 1, 2,
        onClick = { importer.launch(arrayOf("*/*")) },
        leading = { Icon(Icons.Rounded.FileDownload, null) },
    )
    message?.let {
        Text(
            it.text(), Modifier.padding(horizontal = 20.dp, vertical = 8.dp),
            style = MaterialTheme.typography.bodyMedium,
            color = if (failed) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.primary,
        )
    }
    pending?.let { content ->
        AlertDialog(
            onDismissRequest = { pending = null },
            title = { Text(stringResource(R.string.transfer_confirm_title)) },
            text = {
                val count = content.stations.saved.size
                Text(stringResource(R.string.transfer_confirm, content.appVersion) + if (count > 0) "\n\n" + pluralStringResource(R.plurals.radio_backup_confirm, count, count) else "")
            },
            confirmButton = {
                TextButton(onClick = {
                    pending = null
                    SettingsTransfer.apply(context, content)
                    failed = false
                    message = UiText.Res(R.string.transfer_imported)
                    onImported()
                }) { Text(stringResource(R.string.transfer_replace)) }
            },
            dismissButton = { TextButton(onClick = { pending = null }) { Text(stringResource(R.string.cancel)) } },
        )
    }
}

/** Alle Berechtigungen aus dem Manifest mit ihrem Zweck; bei neuen Berechtigungen hier ergänzen. */
private val PERMISSIONS = listOf(
    R.string.permission_audio to R.string.permission_audio_hint,
    R.string.permission_notifications to R.string.permission_notifications_hint,
    R.string.permission_background to R.string.permission_background_hint,
    R.string.permission_internet to R.string.permission_internet_hint,
    R.string.permission_network to R.string.permission_network_hint,
)

@Composable
fun Section(title: String) {
    Text(
        title, Modifier.padding(start = 20.dp, end = 20.dp, top = 24.dp, bottom = 4.dp),
        style = MaterialTheme.typography.titleSmall, color = MaterialTheme.colorScheme.primary,
    )
}

@Composable
private fun QualityRow(label: String, initial: Int, onChange: (Int) -> Unit) {
    var value by remember { mutableIntStateOf(initial) }
    Column(Modifier.fillMaxWidth().padding(horizontal = 20.dp, vertical = 6.dp)) {
        Text(label, style = MaterialTheme.typography.bodyLarge)
        ConnectedChoice(ServerAccess.QUALITIES, value, { value = it; onChange(it) }, Modifier.horizontalScroll(rememberScrollState())) { q ->
            if (q == 0) stringResource(R.string.quality_original) else stringResource(R.string.quality_kbps, q)
        }
    }
}

@Composable
private fun ThemeRow(theme: ThemeMode, onChange: (ThemeMode) -> Unit) {
    ConnectedChoice(ThemeMode.entries, theme, onChange, Modifier.horizontalScroll(rememberScrollState()).padding(horizontal = 20.dp, vertical = 6.dp)) {
        stringResource(themeName(it))
    }
}

/** Lautstärkeangleich, die Vorverstärkung nur, wenn er eingeschaltet ist. */
@Composable
private fun ReplayGainRows() {
    val context = LocalContext.current
    var mode by remember { mutableStateOf(ReplayGainSettings.mode) }
    var preamp by remember { mutableIntStateOf(ReplayGainSettings.preampDb) }
    Column(Modifier.fillMaxWidth().padding(horizontal = 20.dp, vertical = 6.dp)) {
        Text(stringResource(R.string.replay_gain), style = MaterialTheme.typography.bodyLarge)
        Text(stringResource(R.string.replay_gain_hint), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        ConnectedChoice(ReplayGainMode.entries, mode, { mode = it; ReplayGainSettings.setMode(context, it) }, Modifier.horizontalScroll(rememberScrollState())) {
            stringResource(gainName(it))
        }
    }
    if (mode != ReplayGainMode.Off) Column(Modifier.fillMaxWidth().padding(horizontal = 20.dp, vertical = 6.dp)) {
        Text(stringResource(R.string.replay_gain_preamp), style = MaterialTheme.typography.bodyLarge)
        ConnectedChoice(
            ReplayGainSettings.PREAMPS, preamp, { preamp = it; ReplayGainSettings.setPreamp(context, it) }, Modifier.horizontalScroll(rememberScrollState()),
        ) { stringResource(R.string.decibel, if (it > 0) "+$it" else it.toString().replace('-', '−')) }
    }
}

private fun themeName(mode: ThemeMode): Int = when (mode) {
    ThemeMode.System -> R.string.theme_system
    ThemeMode.Light -> R.string.theme_light
    ThemeMode.Dark -> R.string.theme_dark
}

private fun gainName(mode: ReplayGainMode): Int = when (mode) {
    ReplayGainMode.Off -> R.string.off
    ReplayGainMode.Track -> R.string.replay_gain_track
    ReplayGainMode.Album -> R.string.replay_gain_album
}

private fun analyzerName(style: AnalyzerStyle): Int = when (style) {
    AnalyzerStyle.Off -> R.string.off
    AnalyzerStyle.Bars -> R.string.analyzer_bars
    AnalyzerStyle.Blocks -> R.string.analyzer_blocks
    AnalyzerStyle.Boom -> R.string.analyzer_boom
    AnalyzerStyle.Turbine -> R.string.analyzer_turbine
    AnalyzerStyle.Sonogram -> R.string.analyzer_sonogram
    AnalyzerStyle.WaveRubber -> R.string.analyzer_waverubber
    AnalyzerStyle.RainbowCat -> R.string.analyzer_rainbow_cat
    AnalyzerStyle.RainbowComet -> R.string.analyzer_rainbow_comet
}

/** Art des Analyzers im Cover, mit Auswahl beim Antippen. */
@Composable
private fun AnalyzerRow(style: AnalyzerStyle, onChange: (AnalyzerStyle) -> Unit, index: Int, count: Int) {
    var choosing by remember { mutableStateOf(false) }
    GroupedRow(
        stringResource(R.string.cover_analyzer), stringResource(analyzerName(style)), index, count, onClick = { choosing = true },
    )
    if (choosing) AlertDialog(
        onDismissRequest = { choosing = false },
        title = { Text(stringResource(R.string.cover_analyzer)) },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState())) {
                Text(stringResource(R.string.cover_analyzer_hint), Modifier.padding(bottom = 8.dp), style = MaterialTheme.typography.bodySmall)
                Column(Modifier.selectableGroup()) {
                    AnalyzerStyle.entries.forEach { entry ->
                        Row(
                            Modifier.fillMaxWidth().heightIn(min = 48.dp)
                                .selectable(entry == style, role = Role.RadioButton) { choosing = false; onChange(entry) },
                            horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically,
                        ) {
                            RadioButton(selected = entry == style, onClick = null)
                            Text(stringResource(analyzerName(entry)), style = MaterialTheme.typography.bodyLarge)
                        }
                    }
                }
            }
        },
        confirmButton = { TextButton(onClick = { choosing = false }) { Text(stringResource(R.string.cancel)) } },
    )
}

/** Freigabe des Musikordners für die Bilddateien neben der Musik. */
@Composable
private fun CoverFolderRow(index: Int, count: Int) {
    val context = LocalContext.current
    var tree by remember { mutableStateOf(AlbumFolder.tree(context)) }
    var asking by remember { mutableStateOf(false) }
    var failed by remember { mutableStateOf(false) }
    val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri ->
        if (uri == null) return@rememberLauncherForActivityResult
        val songs = AppLibrary.snapshot.value.songs
        failed = !AlbumFolder.holdsMusic(uri, songs.mapTo(HashSet()) { it.relativePath }) || runCatching { AlbumFolder.set(context, uri) }.isFailure
        tree = AlbumFolder.tree(context)
    }
    val current = tree
    GroupedRow(
        stringResource(R.string.cover_folder),
        if (current == null) stringResource(R.string.cover_folder_off) else stringResource(R.string.cover_folder_on, AlbumFolder.name(current)),
        index, count, onClick = { asking = true },
    )
    if (failed) Text(
        stringResource(R.string.cover_folder_failed), Modifier.padding(horizontal = 20.dp, vertical = 8.dp),
        style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.error,
    )
    if (asking) AlertDialog(
        onDismissRequest = { asking = false },
        title = { Text(stringResource(R.string.cover_folder)) },
        text = { Text(stringResource(R.string.cover_folder_hint), Modifier.verticalScroll(rememberScrollState())) },
        confirmButton = {
            TextButton(onClick = {
                asking = false
                failed = false
                picker.launch(current ?: MUSIC_FOLDER)
            }) { Text(stringResource(if (current == null) R.string.sync_choose_folder else R.string.sync_choose_other_folder)) }
        },
        dismissButton = {
            if (current == null) TextButton(onClick = { asking = false }) { Text(stringResource(R.string.cancel)) }
            else TextButton(onClick = { asking = false; AlbumFolder.clear(context); tree = null }) { Text(stringResource(R.string.turn_off)) }
        },
    )
}

/** Vorschlag in der Ordnerauswahl. */
private val MUSIC_FOLDER = DocumentsContract.buildDocumentUri("com.android.externalstorage.documents", "primary:Music")

/** Schalter mit Text als Zeile. */
@Composable
fun SwitchRow(title: String, description: String, initial: Boolean, index: Int = 0, count: Int = 1, onChange: (Boolean) -> Unit) {
    var checked by remember { mutableStateOf(initial) }
    GroupedRow(
        title, description, index, count, onClick = { checked = !checked; onChange(checked) },
        trailing = { Switch(checked = checked, onCheckedChange = { checked = it; onChange(it) }) },
    )
}
