package strawberrytag.android.ui

import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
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
import androidx.compose.material.icons.rounded.Dns
import androidx.compose.material.icons.rounded.FileDownload
import androidx.compose.material.icons.rounded.FileUpload
import androidx.compose.material.icons.rounded.GraphicEq
import androidx.compose.material.icons.rounded.Headphones
import androidx.compose.material.icons.rounded.Sync
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.RadioButton
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.unit.dp
import java.time.LocalDate
import kotlinx.coroutines.launch
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.analyzer.AnalyzerStyle
import strawberrytag.android.data.SettingsTransfer
import strawberrytag.android.playback.ReplayGainMode
import strawberrytag.android.playback.ReplayGainSettings
import strawberrytag.android.server.ServerAccess
import strawberrytag.android.ui.theme.ThemeMode
import strawberrytag.android.text
import strawberrytag.android.uiText

/** Einstellungen der App: eigener Server, Streaming-Qualität, Player, Abgleich der Hörpositionen. */
@Composable
fun SettingsScreen(
    serverEnabled: Boolean,
    onClose: () -> Unit,
    onOpenServer: () -> Unit,
    onOpenSync: () -> Unit,
    onOpenSpokenWorks: () -> Unit,
    theme: ThemeMode,
    onThemeChange: (ThemeMode) -> Unit,
    coverAnalyzer: AnalyzerStyle,
    onCoverAnalyzerChange: (AnalyzerStyle) -> Unit,
    onSettingsImported: () -> Unit,
) {
    // Zählt nach jedem Import hoch, damit die Zeilen ihre Werte neu lesen.
    var imports by remember { mutableIntStateOf(0) }
    Column(Modifier.fillMaxSize().statusBarsPadding().verticalScroll(rememberScrollState())) {
        Row(Modifier.padding(start = 4.dp, end = 16.dp, top = 8.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = onClose) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, stringResource(R.string.back)) }
            Text(stringResource(R.string.settings), style = MaterialTheme.typography.headlineSmall)
        }

        Section(stringResource(R.string.settings_appearance))
        ThemeRow(theme, onThemeChange)

        Section(stringResource(R.string.own_server))
        Text(
            stringResource(R.string.server_hint),
            Modifier.padding(horizontal = 20.dp),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        val host = remember(serverEnabled) {
            if (serverEnabled) runCatching { Uri.parse(ServerAccess.credentials().url).host }.getOrNull().orEmpty() else ""
        }
        GroupedRow(
            stringResource(R.string.server_set_up), if (serverEnabled) stringResource(R.string.server_connected_to, host) else stringResource(R.string.off), 0, 2, onClick = onOpenServer,
            leading = { Icon(Icons.Rounded.Dns, null) },
            trailing = { Icon(Icons.AutoMirrored.Rounded.KeyboardArrowRight, null) },
        )

        key(imports) {
            SwitchRow(
                stringResource(R.string.scrobble),
                stringResource(R.string.scrobble_hint),
                ServerAccess.scrobble, 1, 2,
            ) { ServerAccess.scrobble = it }
        }

        Section(stringResource(R.string.quality))
        Text(
            stringResource(R.string.quality_hint),
            Modifier.padding(horizontal = 20.dp),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        key(imports) {
            QualityRow(stringResource(R.string.quality_wifi), ServerAccess.qualityWifi) { ServerAccess.qualityWifi = it }
            QualityRow(stringResource(R.string.quality_mobile), ServerAccess.qualityMobile) { ServerAccess.qualityMobile = it }
        }
        Text(
            stringResource(R.string.quality_permission),
            Modifier.padding(horizontal = 20.dp, vertical = 4.dp),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )

        Section(stringResource(R.string.settings_player))
        AnalyzerRow(coverAnalyzer, onCoverAnalyzerChange)
        key(imports) { ReplayGainRows() }

        Section(stringResource(R.string.settings_spoken_section))
        GroupedRow(
            stringResource(R.string.spoken_word), stringResource(R.string.settings_spoken_hint), 0, 2, onClick = onOpenSpokenWorks,
            leading = { Icon(Icons.Rounded.Headphones, null) },
            trailing = { Icon(Icons.AutoMirrored.Rounded.KeyboardArrowRight, null) },
        )
        GroupedRow(
            stringResource(R.string.settings_sync), stringResource(R.string.settings_sync_hint), 1, 2, onClick = onOpenSync,
            leading = { Icon(Icons.Rounded.Sync, null) },
            trailing = { Icon(Icons.AutoMirrored.Rounded.KeyboardArrowRight, null) },
        )

        TransferSection(onImported = { imports++; onSettingsImported() })

        Section(stringResource(R.string.permissions))
        Text(
            stringResource(R.string.permissions_hint),
            Modifier.padding(horizontal = 20.dp),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        PERMISSIONS.forEachIndexed { i, (name, purpose) -> GroupedRow(stringResource(name), stringResource(purpose), i, PERMISSIONS.size) }
        Spacer(Modifier.height(24.dp))
    }
}

/** Einstellungen in eine Datei speichern und nach Rückfrage aus einer Datei übernehmen. */
@Composable
private fun TransferSection(onImported: () -> Unit) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var pending by remember { mutableStateOf<SettingsTransfer.Content?>(null) }
    var message by remember { mutableStateOf<UiText?>(null) }
    var failed by remember { mutableStateOf(false) }

    val exporter = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/json")) { uri ->
        if (uri == null) return@rememberLauncherForActivityResult
        scope.launch {
            runCatching { SettingsTransfer.export(context, uri) }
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

    Section(stringResource(R.string.transfer_section))
    Text(
        stringResource(R.string.transfer_hint),
        Modifier.padding(horizontal = 20.dp),
        style = MaterialTheme.typography.bodySmall,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
    )
    GroupedRow(
        stringResource(R.string.transfer_export), stringResource(R.string.transfer_export_hint), 0, 2,
        onClick = { exporter.launch("quavel-android-${LocalDate.now()}.json") },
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
            text = { Text(stringResource(R.string.transfer_confirm, content.appVersion)) },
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
        stringResource(
            when (it) {
                ThemeMode.System -> R.string.theme_system
                ThemeMode.Light -> R.string.theme_light
                ThemeMode.Dark -> R.string.theme_dark
            },
        )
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
            stringResource(
                when (it) {
                    ReplayGainMode.Off -> R.string.off
                    ReplayGainMode.Track -> R.string.replay_gain_track
                    ReplayGainMode.Album -> R.string.replay_gain_album
                },
            )
        }
    }
    if (mode != ReplayGainMode.Off) Column(Modifier.fillMaxWidth().padding(horizontal = 20.dp, vertical = 6.dp)) {
        Text(stringResource(R.string.replay_gain_preamp), style = MaterialTheme.typography.bodyLarge)
        ConnectedChoice(
            ReplayGainSettings.PREAMPS, preamp, { preamp = it; ReplayGainSettings.setPreamp(context, it) }, Modifier.horizontalScroll(rememberScrollState()),
        ) { stringResource(R.string.decibel, if (it > 0) "+$it" else it.toString().replace('-', '−')) }
    }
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
private fun AnalyzerRow(style: AnalyzerStyle, onChange: (AnalyzerStyle) -> Unit) {
    var choosing by remember { mutableStateOf(false) }
    GroupedRow(
        stringResource(R.string.cover_analyzer), stringResource(analyzerName(style)), onClick = { choosing = true },
        leading = { Icon(Icons.Rounded.GraphicEq, null) },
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

/** Schalter mit Text als Zeile. */
@Composable
fun SwitchRow(title: String, description: String, initial: Boolean, index: Int = 0, count: Int = 1, onChange: (Boolean) -> Unit) {
    var checked by remember { mutableStateOf(initial) }
    GroupedRow(
        title, description, index, count, onClick = { checked = !checked; onChange(checked) },
        trailing = { Switch(checked = checked, onCheckedChange = { checked = it; onChange(it) }) },
    )
}
