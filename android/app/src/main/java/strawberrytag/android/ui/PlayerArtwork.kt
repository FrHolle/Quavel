package strawberrytag.android.ui

import android.animation.ValueAnimator
import android.graphics.Bitmap
import android.net.Uri
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.material3.MaterialTheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.withContext
import strawberrytag.android.data.Artwork
import strawberrytag.android.data.CoverAnimation

/**
 * Das große Cover im Player. Ein animiertes Cover läuft, solange [playing] gilt und die App sichtbar ist; sonst, und
 * bei „Animationen entfernen“ in den Systemeinstellungen, ist es ein Standbild wie überall sonst.
 */
@Composable
fun PlayerArtwork(
    uri: Uri?,
    data: ByteArray?,
    playing: Boolean,
    /** Aus beim runden Cover, das sich schon dreht. */
    animated: Boolean,
    modifier: Modifier,
    shape: Shape,
    sizePx: Int,
) {
    val context = LocalContext.current
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    val systemAnimations = rememberSystemAnimations()

    val picture = rememberSameBytes(data)
    val enabled = animated && systemAnimations
    val animation by produceState<CoverAnimation?>(null, uri, picture, enabled, Artwork.generation) {
        value = null
        if (!enabled) return@produceState
        var loaded: CoverAnimation? = null
        try {
            // Nicht abbrechbar, damit ein geöffneter Decoder nie verloren geht.
            withContext(NonCancellable) { loaded = CoverAnimation.load(context, uri, picture, sizePx) }
            // Nur übernehmen, wenn noch derselbe Titel läuft.
            ensureActive()
            value = loaded
            awaitCancellation()
        } finally {
            loaded?.close()
        }
    }
    var frame by remember(animation) { mutableStateOf<Bitmap?>(null) }
    LaunchedEffect(animation, playing, lifecycle) {
        val current = animation ?: return@LaunchedEffect
        if (playing) lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) { current.play { frame = it } }
    }

    val shown = frame
    if (shown == null) {
        ArtworkImage(uri, modifier, shape, sizePx, picture)
    } else {
        // Ersetzt das Standbild, statt darüber zu liegen: Einzelbilder können durchsichtige Stellen haben.
        Box(modifier.clip(shape).background(MaterialTheme.colorScheme.surfaceVariant)) {
            Image(shown.asImageBitmap(), null, Modifier.fillMaxSize(), contentScale = ContentScale.Crop)
        }
    }
}

/** false bei „Animationen entfernen“ in den Systemeinstellungen. */
@Composable
internal fun rememberSystemAnimations(): Boolean {
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    var enabled by remember { mutableStateOf(ValueAnimator.areAnimatorsEnabled()) }
    LaunchedEffect(lifecycle) {
        // Nach einem Besuch in den Systemeinstellungen neu fragen.
        lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) { enabled = ValueAnimator.areAnimatorsEnabled() }
    }
    return enabled
}

private class BytesHolder(var data: ByteArray?)

/** Behält das Array bei gleichem Inhalt, damit eine neue Kopie derselben Daten die Animation nicht von vorn beginnt. */
@Composable
private fun rememberSameBytes(data: ByteArray?): ByteArray? {
    val holder = remember { BytesHolder(data) }
    if (holder.data !== data && !(data != null && holder.data.contentEquals(data))) holder.data = data
    return holder.data
}
