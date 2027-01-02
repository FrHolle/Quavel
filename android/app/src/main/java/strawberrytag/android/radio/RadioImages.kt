package strawberrytag.android.radio

import android.content.Context
import android.graphics.Bitmap
import android.net.Uri
import android.util.LruCache
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import strawberrytag.android.data.ImageData
import strawberrytag.android.playback.RadioItems
import strawberrytag.android.server.ServerAccess

/** Senderbilder, nur über https und nur im Speicher. Gefragt wird nur für gemerkte Sender und den laufenden. */
object RadioImages {
    private val cache = object : LruCache<String, Bitmap>(8 * 1024 * 1024) {
        override fun sizeOf(key: String, value: Bitmap) = value.allocationByteCount
    }

    /** Nicht ladbar, bis die App neu startet; sonst fragte jede Anzeige noch einmal. */
    private val failed = LruCache<String, Boolean>(200)

    /** [id] ist die Kennung des Senders. */
    suspend fun load(context: Context, id: String, sizePx: Int): Bitmap? {
        val station = RadioItems.of(RadioStation.MEDIA_PREFIX + id) ?: RadioStore.get(context).awaitRead().find(id) ?: return null
        val url = station.image.ifEmpty { return null }
        val uri = Uri.parse(url)
        if (ServerAccess.isServerUri(uri)) {
            ServerAccess.init(context)
            return ServerAccess.cover(uri, sizePx)
        }
        val key = "$url@$sizePx"
        cache.get(key)?.let { return it }
        if (failed.get(url) != null) return null
        val data = try {
            RadioHttp.image(url)
        } catch (e: RadioException) {
            // Ohne Netz später noch einmal versuchen.
            if (e.reason != RadioException.Reason.UNREACHABLE) failed.put(url, true)
            return null
        }
        val bitmap = withContext(Dispatchers.Default) { runCatching { ImageData.decode(data, sizePx) }.getOrNull() }
        if (bitmap == null) failed.put(url, true) else cache.put(key, bitmap)
        return bitmap
    }
}
