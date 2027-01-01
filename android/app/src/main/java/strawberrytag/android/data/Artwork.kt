package strawberrytag.android.data

import android.content.Context
import android.graphics.Bitmap
import android.media.MediaMetadataRetriever
import android.net.Uri
import android.os.Build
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
            runCatching { if (Build.VERSION.SDK_INT >= 29) context.contentResolver.loadThumbnail(uri, Size(sizePx, sizePx), null) else null }
                .getOrNull()
                .let { it ?: extraFormat(context, uri, sizePx) }
                ?.also { cache.put(key, it) }
        }
    }

    /** Dateien ohne Cover, damit sie beim Blättern nicht immer wieder gelesen werden. */
    private val without = LruCache<Uri, Boolean>(2000)

    /** Eingebettete Cover, die das System nicht lesen kann (JPEG XL, AVIF vor Android 12). */
    private fun extraFormat(context: Context, uri: Uri, sizePx: Int): Bitmap? {
        if (without.get(uri) != null) return null
        val bitmap = runCatching { embeddedPicture(context, uri) }.getOrNull()
            ?.takeIf { it.size <= ImageData.MAX_BYTES }?.let { ExtraFormats.decode(it, sizePx) }
        if (bitmap == null) without.put(uri, true)
        return bitmap
    }

    /** Das eingebettete Bild einer lokalen Datei, unverändert. media3 liest aus M4A nur JPEG und PNG, das System auch GIF. */
    fun embeddedPicture(context: Context, uri: Uri): ByteArray? {
        if (uri.scheme != "content" && uri.scheme != "file") return null
        // Ohne `use`: AutoCloseable ist die Klasse erst ab Android 10.
        val retriever = MediaMetadataRetriever()
        return try {
            retriever.setDataSource(context, uri)
            retriever.embeddedPicture
        } finally {
            retriever.release()
        }
    }

    /** Zählt hoch, wenn Cover neu geladen werden sollen; die Anzeige hängt daran. */
    var generation by mutableIntStateOf(0)
        private set

    /** Nach dem Schreiben eines Covers neu laden. */
    fun invalidate(uri: Uri) {
        without.remove(uri)
        cache.snapshot().keys.filter { it.startsWith("$uri@") }.forEach { cache.remove(it) }
    }

    /** Sichtbare Cover neu laden, sobald der MediaStore die geänderten Dateien kennt. */
    fun refresh(uris: Collection<Uri>) {
        uris.forEach(::invalidate)
        generation++
    }
}
