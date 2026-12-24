package strawberrytag.android

import android.Manifest
import android.content.ContentResolver
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material3.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.core.content.ContextCompat
import strawberrytag.android.playback.PlaybackService
import strawberrytag.android.sync.AppSync
import strawberrytag.android.ui.App
import strawberrytag.android.ui.theme.StrawberryTheme

class MainActivity : ComponentActivity() {
    private val app: AppModel by viewModels()
    private lateinit var openOnce: OpenOnce

    override fun onCreate(savedInstanceState: Bundle?) {
        // Helle Symbole in Status- und Navigationsleiste, die App ist immer dunkel.
        enableEdgeToEdge(
            statusBarStyle = SystemBarStyle.dark(android.graphics.Color.TRANSPARENT),
            navigationBarStyle = SystemBarStyle.dark(android.graphics.Color.TRANSPARENT),
        )
        super.onCreate(savedInstanceState)
        openOnce = OpenOnce(
            savedInstanceState?.getBoolean(STATE_OPENED),
            fromHistory = intent.flags and Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY != 0,
        )
        app.player.connect()
        setContent {
            var granted by remember { mutableStateOf(hasAudioPermission()) }
            val launcher = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { result ->
                granted = result[audioPermission] == true
            }
            LaunchedEffect(granted) {
                if (granted) {
                    app.reload()
                    if (openOnce.takeStart()) handleViewIntent(intent)
                }
            }
            if (granted) App(app) else Welcome {
                val perms = buildList {
                    add(audioPermission)
                    if (Build.VERSION.SDK_INT >= 33) add(Manifest.permission.POST_NOTIFICATIONS)
                }
                launcher.launch(perms.toTypedArray())
            }
        }
    }

    private var started = false

    /** Beim Zurückkehren neu einlesen, z. B. nach neuen Downloads. */
    override fun onStart() {
        super.onStart()
        if (started && hasAudioPermission()) app.reload()
        started = true
    }

    /** In den Hintergrund: Hörpositionen gleich abgleichen, falls eingerichtet. */
    override fun onStop() {
        super.onStop()
        AppSync.syncSoon()
    }

    override fun onDestroy() {
        if (isFinishing) PlaybackService.onAppClosed()
        super.onDestroy()
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putBoolean(STATE_OPENED, openOnce.done)
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        if (handleViewIntent(intent)) openOnce.replaced()
    }

    /** „Öffnen mit Quavel“ aus einer Dateiverwaltung; false, wenn der Intent etwas anderes ist. */
    private fun handleViewIntent(intent: Intent?): Boolean {
        if (intent?.action != Intent.ACTION_VIEW) return false
        // Nur content://-Adressen: Ein explizites Intent umgeht den Filter im Manifest und könnte sonst
        // die App dazu bringen, http://- oder file://-Adressen zu öffnen.
        val uri = intent.data?.takeIf { it.scheme == ContentResolver.SCHEME_CONTENT } ?: return false
        app.player.playUri(uri)
        return true
    }

    private val audioPermission =
        if (Build.VERSION.SDK_INT >= 33) Manifest.permission.READ_MEDIA_AUDIO else Manifest.permission.READ_EXTERNAL_STORAGE

    private fun hasAudioPermission() =
        ContextCompat.checkSelfPermission(this, audioPermission) == PackageManager.PERMISSION_GRANTED

    private companion object {
        const val STATE_OPENED = "opened"
    }
}

@Composable
private fun Welcome(onGrant: () -> Unit) {
    StrawberryTheme(null) {
        Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
            Column(
                Modifier.padding(32.dp),
                verticalArrangement = Arrangement.Center,
                horizontalAlignment = Alignment.CenterHorizontally,
            ) {
                Icon(
                    painterResource(R.drawable.ic_launcher_foreground), contentDescription = null,
                    tint = Color.Unspecified, modifier = Modifier.size(160.dp),
                )
                Text("Quavel", style = MaterialTheme.typography.headlineMedium)
                Text(
                    "Player und Tag-Werkzeuge für deine eigene Musik. Alles bleibt auf dem Gerät: " +
                        "kein Konto, keine Telemetrie. Ins Netz gehen nur Suchen bei MusicBrainz und LRCLIB sowie Fingerabdrücke an AcoustID, alles nur, wenn du es selbst startest, " +
                        "und, falls du ihn einrichtest, dein eigener Musik-Server.",
                    textAlign = TextAlign.Center,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    modifier = Modifier.padding(vertical = 16.dp),
                )
                Button(onClick = onGrant) { Text("Zugriff auf Musik erlauben") }
            }
        }
    }
}
