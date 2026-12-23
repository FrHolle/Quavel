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
import androidx.compose.ui.unit.dp
import strawberrytag.android.server.ServerAccess

/** Einstellungen der App: eigener Server, Streaming-Qualität, Abgleich der Hörpositionen. */
@Composable
fun SettingsScreen(
    serverEnabled: Boolean,
    onClose: () -> Unit,
    onOpenServer: () -> Unit,
    onOpenSync: () -> Unit,
    onOpenSpokenWorks: () -> Unit,
    onSettingsChanged: () -> Unit,
) {
    Column(Modifier.fillMaxSize().statusBarsPadding().verticalScroll(rememberScrollState())) {
        Row(Modifier.padding(start = 4.dp, end = 16.dp, top = 8.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = onClose) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, "Zurück") }
            Text("Einstellungen", style = MaterialTheme.typography.headlineSmall)
        }

        Section("Eigener Server")
        val host = remember(serverEnabled) {
            if (serverEnabled) runCatching { Uri.parse(ServerAccess.credentials().url).host }.getOrNull().orEmpty() else ""
        }
        ListItem(
            headlineContent = { Text("Server einrichten") },
            supportingContent = { Text(if (serverEnabled) "Verbunden mit $host" else "Aus") },
            leadingContent = { Icon(Icons.Rounded.Dns, null) },
            trailingContent = { Icon(Icons.AutoMirrored.Rounded.KeyboardArrowRight, null) },
            modifier = Modifier.clickable(onClick = onOpenServer),
        )

        SwitchRow(
            "Gehörtes an den Server melden",
            "Meldet Titel vom Server als gehört, wenn sie zur Hälfte oder 4 Minuten gelaufen sind (Scrobbeln). " +
                "Dann stimmen dort „Zuletzt gehört“ und die Statistik.",
            ServerAccess.scrobble,
        ) { ServerAccess.scrobble = it }

        Section("Streaming-Qualität")
        Text(
            "Höchste Bitrate beim Abspielen vom Server. Liegt eine Datei darüber, wandelt der Server sie um; " +
                "das spart Datenvolumen, Springen im Titel kann dann aber länger dauern. „Original“ schickt die Datei unverändert.",
            Modifier.padding(horizontal = 20.dp),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        QualityRow("WLAN", ServerAccess.qualityWifi) { ServerAccess.qualityWifi = it }
        QualityRow("Mobile Daten", ServerAccess.qualityMobile) { ServerAccess.qualityMobile = it }
        Text(
            "Berechtigung „Netzwerkstatus“: Nur dafür prüft die App vor jedem Titel vom Server, ob die Verbindung " +
                "über WLAN oder über mobile Daten läuft (getaktete Netze wie ein Hotspot zählen als mobil). Sie liest " +
                "dabei keine Netzwerknamen, Standorte oder anderen Daten. Android erteilt diese Berechtigung ohne Rückfrage.",
            Modifier.padding(horizontal = 20.dp, vertical = 4.dp),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )

        Section("Hörbücher, Hörspiele und Podcasts")
        ListItem(
            headlineContent = { Text("Hörwerke") },
            supportingContent = { Text("Erkennung nach Genre und Ordner, Rückfrage, Fristen") },
            leadingContent = { Icon(Icons.Rounded.Headphones, null) },
            trailingContent = { Icon(Icons.AutoMirrored.Rounded.KeyboardArrowRight, null) },
            modifier = Modifier.clickable(onClick = onOpenSpokenWorks),
        )
        ListItem(
            headlineContent = { Text("Mit anderen Geräten abgleichen") },
            supportingContent = { Text("Über einen Ordner, den Syncthing, Nextcloud oder OpenCloud abgleicht") },
            leadingContent = { Icon(Icons.Rounded.Sync, null) },
            trailingContent = { Icon(Icons.AutoMirrored.Rounded.KeyboardArrowRight, null) },
            modifier = Modifier.clickable(onClick = onOpenSync),
        )

        Section("Berechtigungen")
        Text(
            "Wofür die App die Berechtigungen von Android braucht:",
            Modifier.padding(horizontal = 20.dp),
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        PERMISSIONS.forEach { (name, purpose) ->
            ListItem(
                headlineContent = { Text(name, style = MaterialTheme.typography.bodyMedium) },
                supportingContent = { Text(purpose, style = MaterialTheme.typography.bodySmall) },
            )
        }
    }
}

/** Alle Berechtigungen aus dem Manifest mit ihrem Zweck; bei neuen Berechtigungen hier ergänzen. */
private val PERMISSIONS = listOf(
    "Musik und Audio" to "Deine Musikdateien finden, abspielen und auf Wunsch ihre Tags bearbeiten.",
    "Benachrichtigungen" to "Die Wiedergabe-Steuerung in der Benachrichtigung und auf dem Sperrbildschirm.",
    "Wiedergabe im Hintergrund" to "Weiterspielen, wenn die App nicht im Vordergrund ist oder der Bildschirm aus ist.",
    "Internet" to "Nur für Suchen bei MusicBrainz und LRCLIB, Fingerabdrücke an AcoustID (alles nur, wenn du es startest) " +
        "und deinen eigenen Server, wenn du ihn eingerichtet hast.",
    "Netzwerkstatus" to "Nur um WLAN und mobile Daten für die Streaming-Qualität zu unterscheiden.",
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
                    label = { Text(if (q == 0) "Original" else "$q kbps") },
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
