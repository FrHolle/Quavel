package strawberrytag.android.ui

import android.net.Uri
import android.text.format.DateUtils
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.Checkbox
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch
import strawberrytag.android.sync.AppSync

private const val MIN_PASSPHRASE = 10

/** Hörpositionen zwischen Geräten abgleichen: Ordner wählen, einrichten oder beitreten, Status. */
@Composable
fun SyncScreen(onClose: () -> Unit) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val state by AppSync.state.collectAsState()
    var picked by remember { mutableStateOf<Uri?>(null) }
    var inspection by remember { mutableStateOf<AppSync.Inspection?>(null) }
    var encrypt by remember { mutableStateOf(false) }
    var passphrase by remember { mutableStateOf("") }
    var repeat by remember { mutableStateOf("") }
    var busy by remember { mutableStateOf(false) }
    var error by remember { mutableStateOf<String?>(null) }

    val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri ->
        if (uri != null) {
            picked = uri
            inspection = null
            error = null
            passphrase = ""
            repeat = ""
            scope.launch { inspection = AppSync.inspect(context, uri).also { error = it.error } }
        }
    }

    fun run(block: suspend () -> String?) {
        busy = true
        error = null
        scope.launch {
            error = block()
            busy = false
            if (error == null) {
                picked = null
                inspection = null
                passphrase = ""
                repeat = ""
            }
        }
    }

    Column(Modifier.fillMaxSize().statusBarsPadding().verticalScroll(rememberScrollState())) {
        Row(Modifier.padding(start = 4.dp, end = 16.dp, top = 8.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = onClose) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, "Zurück") }
            Text("Hörpositionen abgleichen", style = MaterialTheme.typography.headlineSmall)
        }
        Column(Modifier.padding(horizontal = 20.dp, vertical = 8.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Text(
                "Gleicht die Stellen in Hörbüchern, Hörspielen und Podcasts mit anderen Geräten ab, über einen Ordner, " +
                    "den Syncthing, der Nextcloud- oder OpenCloud-Client oder eine NAS-Freigabe auf allen Geräten gleich hält. " +
                    "Strawberrytag liest und schreibt nur Dateien in diesem Ordner und spricht mit keinem Server.",
                style = MaterialTheme.typography.bodyMedium,
            )

            if (state.status != AppSync.Status.OFF) {
                Card(Modifier.fillMaxWidth()) {
                    Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        Text("Ordner: ${state.folderName}" + if (state.encrypted) " (verschlüsselt)" else "", style = MaterialTheme.typography.titleSmall)
                        Text(statusText(state), style = MaterialTheme.typography.bodyMedium)
                        if (state.message.isNotEmpty()) Text(state.message, color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall)
                        if (state.keyInMemoryOnly) {
                            Text("Der Schlüssel ließ sich nicht sicher speichern; nach einem Neustart der App wird die Passphrase wieder gebraucht.", style = MaterialTheme.typography.bodySmall)
                        }
                        if (state.status == AppSync.Status.NEEDS_PASSPHRASE) {
                            PassphraseField("Passphrase", passphrase) { passphrase = it }
                            Button(onClick = { run { AppSync.unlock(passphrase) } }, enabled = !busy && passphrase.isNotEmpty()) { Text("Entsperren") }
                        }
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            Button(onClick = { run { AppSync.syncNow(); null } }, enabled = !busy && state.status != AppSync.Status.SYNCING) { Text("Jetzt abgleichen") }
                            OutlinedButton(onClick = { run { AppSync.disable(); null } }, enabled = !busy) { Text("Ausschalten") }
                        }
                    }
                }
            }

            Text(if (state.status == AppSync.Status.OFF) "Einrichten" else "Anderen Ordner wählen", style = MaterialTheme.typography.titleMedium)
            OutlinedButton(onClick = { picker.launch(null) }, enabled = !busy) { Text(if (picked == null) "Ordner wählen …" else "Anderen Ordner wählen …") }

            val info = inspection
            if (picked != null && info != null && info.error == null) {
                if (info.exists) {
                    Text(
                        if (info.encrypted) "In diesem Ordner ist schon ein verschlüsselter Sync eingerichtet. Zum Beitreten die Passphrase eingeben."
                        else "In diesem Ordner ist schon ein Sync eingerichtet.",
                        style = MaterialTheme.typography.bodyMedium,
                    )
                    if (info.encrypted) PassphraseField("Passphrase", passphrase) { passphrase = it }
                    Button(
                        onClick = { run { AppSync.setup(context, picked!!, passphrase.takeIf { info.encrypted }) } },
                        enabled = !busy && (!info.encrypted || passphrase.isNotEmpty()),
                    ) { Text("Diesem Sync-Ordner beitreten") }
                } else {
                    Text("In diesem Ordner wird der Unterordner „Strawberrytag-Sync“ angelegt.", style = MaterialTheme.typography.bodyMedium)
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Checkbox(encrypt, { encrypt = it })
                        Text("Ende-zu-Ende mit einer Passphrase verschlüsseln")
                    }
                    if (encrypt) {
                        PassphraseField("Passphrase (mindestens $MIN_PASSPHRASE Zeichen)", passphrase) { passphrase = it }
                        PassphraseField("Passphrase wiederholen", repeat) { repeat = it }
                        Text(
                            "Jedes Gerät braucht die Passphrase einmal beim Beitreten. Ohne Passphrase gibt es keine Wiederherstellung.",
                            style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.error,
                        )
                    }
                    val valid = !encrypt || (passphrase.length >= MIN_PASSPHRASE && passphrase == repeat)
                    Button(onClick = { run { AppSync.setup(context, picked!!, passphrase.takeIf { encrypt }) } }, enabled = !busy && valid) {
                        Text("Sync-Ordner einrichten")
                    }
                }
            }
            if (busy) CircularProgressIndicator()
            error?.let { Text(it, color = MaterialTheme.colorScheme.error) }
        }
    }
}

@Composable
private fun PassphraseField(label: String, value: String, onChange: (String) -> Unit) {
    OutlinedTextField(
        value, onChange, Modifier.fillMaxWidth(), label = { Text(label) }, singleLine = true,
        visualTransformation = PasswordVisualTransformation(),
        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password, autoCorrectEnabled = false),
    )
}

private fun statusText(state: AppSync.State): String = when (state.status) {
    AppSync.Status.OFF -> "Aus"
    AppSync.Status.NEEDS_PASSPHRASE -> "Gesperrt"
    AppSync.Status.SYNCING -> "Gleicht ab …"
    AppSync.Status.ERROR -> "Fehler"
    AppSync.Status.IDLE -> if (state.lastSyncMs > 0) "Zuletzt abgeglichen " + DateUtils.getRelativeTimeSpanString(state.lastSyncMs) else "Bereit"
}
