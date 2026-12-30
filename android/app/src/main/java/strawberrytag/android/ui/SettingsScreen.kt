package strawberrytag.android.ui

import android.net.Uri
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.automirrored.rounded.KeyboardArrowRight
import androidx.compose.material.icons.rounded.Dns
import androidx.compose.material.icons.rounded.Headphones
import androidx.compose.material.icons.rounded.Sync
import androidx.compose.material3.FilterChip
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.ListItem
import androidx.compose.material3.MaterialTheme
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
import androidx.compose.ui.unit.dp
import strawberrytag.android.R
import strawberrytag.android.server.ServerAccess

/** Einstellungen der App: eigener Server, Streaming-Qualität, Player, Abgleich der Hörpositionen. */
@Composable
fun SettingsScreen(
    serverEnabled: Boolean,
    onClose: () -> Unit,
    onOpenServer: () -> Unit,
    onOpenSync: () -> Unit,
    onOpenSpokenWorks: () -> Unit,
    coverAnalyzer: Boolean,
    onCoverAnalyzerChange: (Boolean) -> Unit,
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
        ListItem(
            headlineContent = { Text(stringResource(R.string.server_set_up)) },
            supportingContent = { Text(if (serverEnabled) stringResource(R.string.server_connected_to, host) else stringResource(R.string.off)) },
            leadingContent = { Icon(Icons.Rounded.Dns, null) },
            trailingContent = { Icon(Icons.AutoMirrored.Rounded.KeyboardArrowRight, null) },
            modifier = Modifier.clickable(onClick = onOpenServer),
        )

        SwitchRow(
            stringResource(R.string.scrobble),
            stringResource(R.string.scrobble_hint),
            ServerAccess.scrobble,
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
        SwitchRow(stringResource(R.string.cover_analyzer), stringResource(R.string.cover_analyzer_hint), coverAnalyzer, onCoverAnalyzerChange)

        Section(stringResource(R.string.settings_spoken_section))
        ListItem(
            headlineContent = { Text(stringResource(R.string.spoken_word)) },
            supportingContent = { Text(stringResource(R.string.settings_spoken_hint)) },
            leadingContent = { Icon(Icons.Rounded.Headphones, null) },
            trailingContent = { Icon(Icons.AutoMirrored.Rounded.KeyboardArrowRight, null) },
            modifier = Modifier.clickable(onClick = onOpenSpokenWorks),
        )
        ListItem(
            headlineContent = { Text(stringResource(R.string.settings_sync)) },
            supportingContent = { Text(stringResource(R.string.settings_sync_hint)) },
            leadingContent = { Icon(Icons.Rounded.Sync, null) },
            trailingContent = { Icon(Icons.AutoMirrored.Rounded.KeyboardArrowRight, null) },
            modifier = Modifier.clickable(onClick = onOpenSync),
        )

        Section(stringResource(R.string.permissions))
        Text(
            stringResource(R.string.permissions_hint),
            Modifier.padding(horizontal = 20.dp),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        PERMISSIONS.forEach { (name, purpose) ->
            ListItem(
                headlineContent = { Text(stringResource(name), style = MaterialTheme.typography.bodyMedium) },
                supportingContent = { Text(stringResource(purpose), style = MaterialTheme.typography.bodySmall) },
            )
        }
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
    HorizontalDivider(Modifier.padding(top = 12.dp))
    Text(
        title, Modifier.padding(start = 20.dp, end = 20.dp, top = 16.dp, bottom = 4.dp),
        style = MaterialTheme.typography.titleSmall, color = MaterialTheme.colorScheme.primary,
    )
}

@Composable
private fun QualityRow(label: String, initial: Int, onChange: (Int) -> Unit) {
    var value by remember { mutableIntStateOf(initial) }
    Column(Modifier.fillMaxWidth().padding(horizontal = 20.dp, vertical = 6.dp)) {
        Text(label, style = MaterialTheme.typography.bodyLarge)
        Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            ServerAccess.QUALITIES.forEach { q ->
                FilterChip(
                    selected = value == q,
                    onClick = { value = q; onChange(q) },
                    label = { Text(if (q == 0) stringResource(R.string.quality_original) else stringResource(R.string.quality_kbps, q)) },
                )
            }
        }
    }
}

/** Schalter mit Text als Zeile. */
@Composable
fun SwitchRow(title: String, description: String, initial: Boolean, onChange: (Boolean) -> Unit) {
    var checked by remember { mutableStateOf(initial) }
    ListItem(
        headlineContent = { Text(title) },
        supportingContent = { Text(description) },
        trailingContent = { Switch(checked = checked, onCheckedChange = { checked = it; onChange(it) }) },
        modifier = Modifier.clickable { checked = !checked; onChange(checked) },
    )
}
