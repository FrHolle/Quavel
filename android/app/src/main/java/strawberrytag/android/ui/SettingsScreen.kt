package strawberrytag.android.ui

import android.net.Uri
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
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.unit.dp
import strawberrytag.android.R
import strawberrytag.android.analyzer.AnalyzerStyle
import strawberrytag.android.server.ServerAccess

/** Einstellungen der App: eigener Server, Streaming-Qualität, Player, Abgleich der Hörpositionen. */
@Composable
fun SettingsScreen(
    serverEnabled: Boolean,
    onClose: () -> Unit,
    onOpenServer: () -> Unit,
    onOpenSync: () -> Unit,
    onOpenSpokenWorks: () -> Unit,
    coverAnalyzer: AnalyzerStyle,
    onCoverAnalyzerChange: (AnalyzerStyle) -> Unit,
    onSettingsChanged: () -> Unit,
) {
    Column(Modifier.fillMaxSize().statusBarsPadding().verticalScroll(rememberScrollState())) {
        Row(Modifier.padding(start = 4.dp, end = 16.dp, top = 8.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = onClose) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, stringResource(R.string.back)) }
            Text(stringResource(R.string.settings), style = MaterialTheme.typography.headlineSmall)
        }

        Section(stringResource(R.string.own_server))
        val host = remember(serverEnabled) {
            if (serverEnabled) runCatching { Uri.parse(ServerAccess.credentials().url).host }.getOrNull().orEmpty() else ""
        }
        GroupedRow(
            stringResource(R.string.server_set_up), if (serverEnabled) stringResource(R.string.server_connected_to, host) else stringResource(R.string.off), 0, 2, onClick = onOpenServer,
            leading = { Icon(Icons.Rounded.Dns, null) },
            trailing = { Icon(Icons.AutoMirrored.Rounded.KeyboardArrowRight, null) },
        )

        SwitchRow(
            stringResource(R.string.scrobble),
            stringResource(R.string.scrobble_hint),
            ServerAccess.scrobble, 1, 2,
        ) { ServerAccess.scrobble = it }

        Section(stringResource(R.string.quality))
        Text(
            stringResource(R.string.quality_hint),
            Modifier.padding(horizontal = 20.dp),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        QualityRow(stringResource(R.string.quality_wifi), ServerAccess.qualityWifi) { ServerAccess.qualityWifi = it }
        QualityRow(stringResource(R.string.quality_mobile), ServerAccess.qualityMobile) { ServerAccess.qualityMobile = it }
        Text(
            stringResource(R.string.quality_permission),
            Modifier.padding(horizontal = 20.dp, vertical = 4.dp),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )

        Section(stringResource(R.string.settings_player))
        AnalyzerRow(coverAnalyzer, onCoverAnalyzerChange)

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
