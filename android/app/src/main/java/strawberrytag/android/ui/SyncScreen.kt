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
import androidx.compose.material3.Card
import androidx.compose.material3.Checkbox
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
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
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.launch
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.sync.AppSync
import strawberrytag.android.text

private const val MIN_PASSPHRASE = 10

/** Hörpositionen, Bewertungen und Zähler zwischen Geräten abgleichen: Ordner wählen, einrichten oder beitreten, Status. */
@Composable
fun SyncScreen(onClose: () -> Unit) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val state by AppSync.state.collectAsState()
    val options by AppSync.options.collectAsState()
    val preview by AppSync.preview.collectAsState()
    var picked by remember { mutableStateOf<Uri?>(null) }
    var inspection by remember { mutableStateOf<AppSync.Inspection?>(null) }
    var encrypt by remember { mutableStateOf(false) }
    var passphrase by remember { mutableStateOf("") }
    var repeat by remember { mutableStateOf("") }
    var busy by remember { mutableStateOf(false) }
    var error by remember { mutableStateOf<UiText?>(null) }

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

    fun run(block: suspend () -> UiText?) {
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

    // Hier wird die Passphrase eingegeben.
    SecureWindow()

    Column(Modifier.fillMaxSize().statusBarsPadding().verticalScroll(rememberScrollState())) {
        Row(Modifier.padding(start = 4.dp, end = 16.dp, top = 8.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = onClose) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, stringResource(R.string.back)) }
            Text(stringResource(R.string.sync_title), style = MaterialTheme.typography.headlineSmall)
        }
        Column(Modifier.padding(horizontal = 20.dp, vertical = 8.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Text(
                stringResource(R.string.sync_intro),
                style = MaterialTheme.typography.bodyMedium,
            )
            Card(Modifier.fillMaxWidth()) {
                Text(stringResource(R.string.sync_clouds), Modifier.padding(16.dp), style = MaterialTheme.typography.bodySmall)
            }

            if (state.status != AppSync.Status.OFF) {
                Card(Modifier.fillMaxWidth()) {
                    Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        Text(stringResource(if (state.encrypted) R.string.sync_folder_encrypted else R.string.sync_folder, state.folderName), style = MaterialTheme.typography.titleSmall)
                        Text(statusText(state), style = MaterialTheme.typography.bodyMedium)
                        state.message?.let { Text(it.text(), color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall) }
                        if (state.keyInMemoryOnly) {
                            Text(stringResource(R.string.sync_key_in_memory), style = MaterialTheme.typography.bodySmall)
                        }
                        if (state.status == AppSync.Status.NEEDS_PASSPHRASE) {
                            PassphraseField(stringResource(R.string.passphrase), passphrase) { passphrase = it }
                            Button(onClick = { run { AppSync.unlock(passphrase) } }, enabled = !busy && passphrase.isNotEmpty()) { Text(stringResource(R.string.sync_unlock)) }
                        }
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            Button(onClick = { run { AppSync.syncNow(); null } }, enabled = !busy && state.status != AppSync.Status.SYNCING) { Text(stringResource(R.string.sync_now)) }
                            OutlinedButton(onClick = { run { AppSync.disable(); null } }, enabled = !busy) { Text(stringResource(R.string.turn_off)) }
                        }
                    }
                }
            }

            if (state.status != AppSync.Status.OFF) {
                Text(stringResource(R.string.sync_contents), style = MaterialTheme.typography.titleMedium)
                Text(stringResource(if (state.encrypted) R.string.sync_contents_hint else R.string.sync_contents_hint_plain), style = MaterialTheme.typography.bodyMedium)
                Column {
                    SwitchRow(stringResource(R.string.sync_ratings), stringResource(R.string.sync_ratings_hint), options.ratings, 0, 2) { AppSync.setOptions(AppSync.options.value.copy(ratings = it)) }
                    SwitchRow(stringResource(R.string.sync_plays), stringResource(R.string.sync_plays_hint), options.plays, 1, 2) { AppSync.setOptions(AppSync.options.value.copy(plays = it)) }
                }
                preview?.let { p ->
                    Card(Modifier.fillMaxWidth()) {
                        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                            if (p.ratings) Text(stringResource(R.string.sync_preview_ratings, p.ratingsOut, p.ratingsIn), style = MaterialTheme.typography.bodyMedium)
                            if (p.plays) Text(stringResource(R.string.sync_preview_plays, p.playsOut, p.playsIn), style = MaterialTheme.typography.bodyMedium)
                            Text(stringResource(R.string.sync_preview_hint), style = MaterialTheme.typography.bodySmall)
                            Button(onClick = { run { AppSync.confirmTitles(); null } }, enabled = !busy) { Text(stringResource(R.string.sync_preview_start)) }
                        }
                    }
                }
            }

            Text(if (state.status == AppSync.Status.OFF) stringResource(R.string.sync_set_up_section) else stringResource(R.string.sync_other_folder), style = MaterialTheme.typography.titleMedium)
            OutlinedButton(onClick = { picker.launch(null) }, enabled = !busy) { Text(if (picked == null) stringResource(R.string.sync_choose_folder) else stringResource(R.string.sync_choose_other_folder)) }

            val info = inspection
            if (picked != null && info != null && info.error == null) {
                if (info.exists) {
                    Text(
                        if (info.encrypted) stringResource(R.string.sync_exists_encrypted)
                        else stringResource(R.string.sync_exists),
                        style = MaterialTheme.typography.bodyMedium,
                    )
                    if (info.encrypted) PassphraseField(stringResource(R.string.passphrase), passphrase) { passphrase = it }
                    Button(
                        onClick = { run { AppSync.setup(context, picked!!, passphrase.takeIf { info.encrypted }) } },
                        enabled = !busy && (!info.encrypted || passphrase.isNotEmpty()),
                    ) { Text(stringResource(R.string.sync_join)) }
                } else {
                    Text(stringResource(R.string.sync_creates_folder), style = MaterialTheme.typography.bodyMedium)
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Checkbox(encrypt, { encrypt = it })
                        Text(stringResource(R.string.sync_encrypt))
                    }
                    if (encrypt) {
                        PassphraseField(stringResource(R.string.passphrase_new, MIN_PASSPHRASE), passphrase) { passphrase = it }
                        PassphraseField(stringResource(R.string.passphrase_repeat), repeat) { repeat = it }
                        Text(
                            stringResource(R.string.passphrase_warning),
                            style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.error,
                        )
                    }
                    val valid = !encrypt || (passphrase.length >= MIN_PASSPHRASE && passphrase == repeat)
                    Button(onClick = { run { AppSync.setup(context, picked!!, passphrase.takeIf { encrypt }) } }, enabled = !busy && valid) {
                        Text(stringResource(R.string.sync_set_up))
                    }
                }
            }
            if (busy) LoadingIndicator()
            error?.let { Text(it.text(), color = MaterialTheme.colorScheme.error) }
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

@Composable
private fun statusText(state: AppSync.State): String = when (state.status) {
    AppSync.Status.OFF -> stringResource(R.string.off)
    AppSync.Status.NEEDS_PASSPHRASE -> stringResource(R.string.sync_status_locked)
    AppSync.Status.SYNCING -> stringResource(R.string.sync_status_syncing)
    AppSync.Status.ERROR -> stringResource(R.string.error)
    AppSync.Status.IDLE -> if (state.lastSyncMs > 0) stringResource(R.string.sync_status_last, DateUtils.getRelativeTimeSpanString(state.lastSyncMs)) else stringResource(R.string.sync_status_ready)
}
