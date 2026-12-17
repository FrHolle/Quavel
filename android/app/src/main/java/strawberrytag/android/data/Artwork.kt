package strawberrytag.android.data

import android.content.Context
import android.graphics.Bitmap
import android.net.Uri
import android.util.LruCache
import android.util.Size
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.setValue
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import strawberrytag.android.server.ServerAccess

/** Lädt Cover über die Vorschaubilder des Systems (eingebettet oder cover.jpg), mit kleinem Speicher-Cache. */
object Artwork {
    private val cache = object : LruCache<String, Bitmap>(48 * 1024 * 1024) {
        override fun sizeOf(key: String, value: Bitmap) = value.allocationByteCount
    }

    suspend fun load(context: Context, uri: Uri, sizePx: Int): Bitmap? {
        // Titel vom eigenen Server: Cover über die Server-Anbindung, mit eigenem Cache.
        if (ServerAccess.isServerUri(uri)) {
            ServerAccess.init(context)
            return ServerAccess.cover(uri, sizePx)
        }
        val key = "$uri@$sizePx"
        cache.get(key)?.let { return it }
        return withContext(Dispatchers.IO) {
            runCatching { context.contentResolver.loadThumbnail(uri, Size(sizePx, sizePx), null) }
                .getOrNull()
                ?.also { cache.put(key, it) }
        }
    }

    /** Zählt hoch, wenn Cover neu geladen werden sollen; die Anzeige hängt daran. */
    var generation by mutableIntStateOf(0)
        private set

    /** Nach dem Schreiben eines Covers neu laden. */
    fun invalidate(uri: Uri) {
        cache.snapshot().keys.filter { it.startsWith("$uri@") }.forEach { cache.remove(it) }
    }

    /** Sichtbare Cover neu laden, sobald der MediaStore die geänderten Dateien kennt. */
    fun refresh(uris: Collection<Uri>) {
        uris.forEach(::invalidate)
        generation++
    }
}
