package strawberrytag.android

import android.Manifest
import android.app.KeyguardManager
import android.app.SearchManager
import android.content.ContentResolver
import android.content.Intent
import android.graphics.Color.TRANSPARENT
import android.os.Build
import android.os.Bundle
import android.provider.MediaStore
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
import strawberrytag.android.ui.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveableStateHolder
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import strawberrytag.android.data.AppLibrary
import strawberrytag.android.playback.PlaybackService
import strawberrytag.android.server.sync.ServerSync
import strawberrytag.android.sync.AppSync
import strawberrytag.android.ui.App
import strawberrytag.android.ui.LockedPlayer
import strawberrytag.android.ui.theme.StrawberryTheme
import strawberrytag.android.ui.theme.isDark
import strawberrytag.android.widget.PlayerWidget
import strawberrytag.android.widget.WidgetAnalyzer

class MainActivity : ComponentActivity() {
    private val app: AppModel by viewModels()
    private lateinit var openOnce: OpenOnce
    private val keyguard by lazy { getSystemService(KeyguardManager::class.java) }

    /** Großer Player offen und der Schalter für den Sperrbildschirm an: Nur dann darf die Activity über der Sperre stehen. */
    private var lockable by mutableStateOf(false)
    private var locked by mutableStateOf(false)

    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        openOnce = OpenOnce(
            savedInstanceState?.getBoolean(STATE_OPENED),
            fromHistory = intent.flags and Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY != 0,
        )
        // Auch nach Drehen oder Farbwechsel bei gesperrtem Gerät bleibt der Player stehen.
        if (savedInstanceState?.getBoolean(STATE_LOCKABLE) == true && app.prefs.lockScreenPlayer) allowOverLock(true)
        checkLock()
        lifecycleScope.launch {
            // Das System meldet der App eine Sperre bei eingeschaltetem Bildschirm nicht, z. B. aus dem Ein/Aus-Menü.
            repeatOnLifecycle(Lifecycle.State.STARTED) {
                while (true) {
                    if (lockable) checkLock()
                    delay(LOCK_CHECK_MS)
                }
            }
        }
        app.player.connect()
        // Nach dem Wechsel der App-Sprache entsteht die Activity neu; das Widget soll mitziehen.
        PlayerWidget.refresh(this)
        setContent {
            val theme by app.theme.collectAsState()
            val dark = theme.isDark()
            // Symbole in Status- und Navigationsleiste passend zur App, nicht zum System.
            LaunchedEffect(dark) {
                val style = if (dark) SystemBarStyle.dark(TRANSPARENT) else SystemBarStyle.light(TRANSPARENT, TRANSPARENT)
                enableEdgeToEdge(style, style)
            }
            var granted by remember { mutableStateOf(hasAudioPermission()) }
            val launcher = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { result ->
                granted = result[audioPermission] == true
            }
            LaunchedEffect(granted) {
                if (granted) {
                    app.reload()
                    if (openOnce.takeStart()) handleIntent(intent)
                }
            }
            val states = rememberSaveableStateHolder()
            // Gesperrt erscheint nie die App selbst, nur der reduzierte Player.
            if (granted && lockable && locked) LockedPlayer(
                // In den Hintergrund wie mit der Home-Taste. Nähme die Activity nur setShowWhenLocked zurück, bliebe sie
                // noch rund fünf Sekunden stehen, bis der Sperrbildschirm kommt.
                app, dark, onDismiss = { moveTaskToBack(true) }, onUnlock = ::requestUnlock,
            ) else if (granted) states.SaveableStateProvider("app") {
                App(app, dark, onLockable = ::allowOverLock)
            } else Welcome(dark) {
                val perms = buildList {
                    add(audioPermission)
                    if (Build.VERSION.SDK_INT >= 33) add(Manifest.permission.POST_NOTIFICATIONS)
                }
                launcher.launch(perms.toTypedArray())
            }
        }
    }

    private fun allowOverLock(allow: Boolean) {
        if (allow != lockable) setShowWhenLocked(allow)
        lockable = allow
    }

    private fun requestUnlock() = keyguard.requestDismissKeyguard(this, object : KeyguardManager.KeyguardDismissCallback() {
        override fun onDismissSucceeded() = checkLock()
    })

    private fun checkLock() {
        locked = keyguard.isKeyguardLocked
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        checkLock()
    }

    private var started = false

    /** Beim Zurückkehren neu einlesen, z. B. nach neuen Downloads. */
    override fun onStart() {
        super.onStart()
        checkLock()
        WidgetAnalyzer.appVisible = true
        if (started && hasAudioPermission()) app.reload()
        started = true
        ServerSync.syncSoon()
    }

    /** In den Hintergrund: Hörpositionen gleich abgleichen, falls eingerichtet. */
    override fun onStop() {
        super.onStop()
        // Die Art des Analyzers kann sich in den Einstellungen geändert haben.
        PlayerWidget.refresh(this)
        WidgetAnalyzer.appVisible = false
        AppSync.syncSoon()
        ServerSync.syncSoon()
    }

    override fun onDestroy() {
        if (isFinishing) PlaybackService.onAppClosed()
        super.onDestroy()
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putBoolean(STATE_OPENED, openOnce.done)
        outState.putBoolean(STATE_LOCKABLE, lockable)
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        if (handleIntent(intent)) openOnce.replaced()
    }

    /** Sprachbefehl oder „Öffnen mit Quavel“ aus einer Dateiverwaltung; false, wenn der Intent etwas anderes ist. */
    private fun handleIntent(intent: Intent?): Boolean {
        if (intent?.action == MediaStore.INTENT_ACTION_MEDIA_PLAY_FROM_SEARCH) {
            // Nur die Art der gesuchten Musik übernehmen, nicht alles, was der Absender mitschickt.
            val kind = Bundle().apply { putString(MediaStore.EXTRA_MEDIA_FOCUS, intent.getStringExtra(MediaStore.EXTRA_MEDIA_FOCUS)) }
            app.player.playFromSearch(intent.getStringExtra(SearchManager.QUERY).orEmpty().take(MAX_QUERY), kind)
            return true
        }
        if (intent?.action != Intent.ACTION_VIEW) return false
        // Nur content://-Adressen: Ein explizites Intent umgeht den Filter im Manifest und könnte sonst
        // die App dazu bringen, http://- oder file://-Adressen zu öffnen.
        val uri = intent.data?.takeIf { it.scheme == ContentResolver.SCHEME_CONTENT } ?: return false
        app.player.playUri(uri)
        return true
    }

    private val audioPermission = AppLibrary.permission

    private fun hasAudioPermission() = AppLibrary.canRead(this)

    private companion object {
        const val STATE_OPENED = "opened"
        const val STATE_LOCKABLE = "lockable"
        const val LOCK_CHECK_MS = 500L
        const val MAX_QUERY = 200
    }
}

@Composable
private fun Welcome(dark: Boolean, onGrant: () -> Unit) {
    StrawberryTheme(null, dark) {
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
                    stringResource(R.string.welcome_text),
                    textAlign = TextAlign.Center,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    modifier = Modifier.padding(vertical = 16.dp),
                )
                Button(onClick = onGrant) { Text(stringResource(R.string.welcome_grant)) }
            }
        }
    }
}
