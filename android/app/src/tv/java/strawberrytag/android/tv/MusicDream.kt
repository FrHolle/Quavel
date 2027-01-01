package strawberrytag.android.tv

import android.service.dreams.DreamService
import android.util.Log
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.platform.ComposeView
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleRegistry
import androidx.lifecycle.setViewTreeLifecycleOwner
import androidx.media3.common.Player
import androidx.savedstate.SavedStateRegistry
import androidx.savedstate.SavedStateRegistryController
import androidx.savedstate.SavedStateRegistryOwner
import androidx.savedstate.setViewTreeSavedStateRegistryOwner
import strawberrytag.android.playback.PlaybackService

/** [MusicSaver] als Bildschirmschoner des Systems. Läuft im selben Prozess wie der [PlaybackService] und liest dessen Player nur mit. */
class MusicDream : DreamService(), SavedStateRegistryOwner {
    override val lifecycle = LifecycleRegistry(this)
    private val saved = SavedStateRegistryController.create(this)
    override val savedStateRegistry: SavedStateRegistry get() = saved.savedStateRegistry

    private var state by mutableStateOf(SaverState())
    private var player: Player? = null
    private val listener = object : Player.Listener {
        override fun onEvents(player: Player, events: Player.Events) = read(player)
    }

    override fun onCreate() {
        super.onCreate()
        saved.performRestore(null)
        lifecycle.currentState = Lifecycle.State.CREATED
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        isInteractive = false
        isFullscreen = true
        val style = SaverStyles.load(this)
        window.decorView.setViewTreeLifecycleOwner(this)
        window.decorView.setViewTreeSavedStateRegistryOwner(this)
        setContentView(ComposeView(this).apply { setContent { MusicSaver(style, state) } })
    }

    override fun onDreamingStarted() {
        super.onDreamingStarted()
        player = PlaybackService.player?.also { it.addListener(listener); read(it) }
        Log.i("QuavelTvProbe", "Schoner des Systems, Player ${if (player == null) "fehlt" else "da"}, läuft: ${state.playing}")
        lifecycle.currentState = Lifecycle.State.RESUMED
    }

    override fun onDreamingStopped() {
        lifecycle.currentState = Lifecycle.State.CREATED
        player?.removeListener(listener)
        player = null
        super.onDreamingStopped()
    }

    override fun onDestroy() {
        lifecycle.currentState = Lifecycle.State.DESTROYED
        super.onDestroy()
    }

    private fun read(player: Player) {
        val meta = player.mediaMetadata
        state = SaverState(meta.title?.toString().orEmpty(), meta.artist?.toString().orEmpty(), player.isPlaying)
    }
}
