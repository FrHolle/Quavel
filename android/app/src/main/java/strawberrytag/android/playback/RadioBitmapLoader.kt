package strawberrytag.android.playback

import android.content.Context
import android.graphics.Bitmap
import android.net.Uri
import androidx.annotation.OptIn
import androidx.media3.common.MediaMetadata
import androidx.media3.common.util.BitmapLoader
import androidx.media3.common.util.UnstableApi
import com.google.common.util.concurrent.ListenableFuture
import java.io.IOException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.guava.future
import strawberrytag.android.radio.RadioImages

/** Senderbilder für Benachrichtigung und Sperrbildschirm, alles andere lädt [other]. */
@OptIn(UnstableApi::class)
internal class RadioBitmapLoader(private val context: Context, private val scope: CoroutineScope, private val other: BitmapLoader) : BitmapLoader {
    override fun supportsMimeType(mimeType: String): Boolean = other.supportsMimeType(mimeType)
    override fun decodeBitmap(data: ByteArray): ListenableFuture<Bitmap> = other.decodeBitmap(data)

    override fun loadBitmapFromMetadata(metadata: MediaMetadata): ListenableFuture<Bitmap>? =
        metadata.artworkUri?.takeIf { RadioItems.imageId(it) != null }?.let(::loadBitmap) ?: other.loadBitmapFromMetadata(metadata)

    override fun loadBitmap(uri: Uri): ListenableFuture<Bitmap> {
        val id = RadioItems.imageId(uri) ?: return other.loadBitmap(uri)
        return scope.future { RadioImages.load(context, id, 512) ?: throw IOException("Kein Senderbild") }
    }
}
