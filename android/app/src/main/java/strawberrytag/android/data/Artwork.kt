package strawberrytag.android.data

import android.content.Context
import android.graphics.Bitmap
import android.media.MediaMetadataRetriever
import android.net.Uri
import android.util.LruCache
import android.util.Size
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.setValue
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import strawberrytag.android.playback.RadioItems
import strawberrytag.android.radio.RadioImages
import strawberrytag.android.server.ServerAccess

/**
 * Lädt Cover als Standbild, mit kleinem Speicher-Cache: über die Vorschaubilder des Systems (eingebettet oder ein JPEG oder PNG
 * im Ordner) und, wenn der Musikordner freigegeben ist, aus den Bilddateien daneben, siehe [AlbumFolder].
 */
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
        RadioItems.imageId(uri)?.let { return RadioImages.load(context, it, sizePx) }
        val key = "$uri@$sizePx"
        cache.get(key)?.let { return it }
        return withContext(Dispatchers.IO) {
            val file = AlbumFolder.find(context, uri)
            // Wie am Desktop gilt das eingebettete Cover zuerst. Gefragt wird nur, wenn das System ein anderes Bild nehmen könnte.
            val fromFile = file != null && file.systemMayDiffer && !hasEmbedded(context, uri)
            val bitmap = (if (fromFile) folderImage(context, file, sizePx) else null)
                ?: runCatching { context.contentResolver.loadThumbnail(uri, Size(sizePx, sizePx), null) }.getOrNull()
                ?: extraFormat(context, uri, sizePx)
                ?: if (fromFile) null else folderImage(context, file, sizePx)
            bitmap?.also { cache.put(key, it) }
        }
    }

    private fun folderImage(context: Context, file: AlbumFolder.Cover?, sizePx: Int): Bitmap? =
        file?.let { AlbumFolder.read(context, it.image) }?.let { ImageData.decode(it, sizePx) }

    private fun hasEmbedded(context: Context, uri: Uri): Boolean =
        without.get(uri) == null && runCatching { embeddedPicture(context, uri) != null }.getOrDefault(true)

    /** Unveränderte Bilddaten des Covers einer lokalen Datei: eingebettet, sonst aus dem Ordner. */
    fun original(context: Context, uri: Uri): ByteArray? =
        embeddedPicture(context, uri) ?: AlbumFolder.find(context, uri)?.let { AlbumFolder.read(context, it.image) }

    /** Dateien ohne lesbares eingebettetes Cover, damit sie beim Blättern nicht immer wieder gelesen werden. */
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
        return MediaMetadataRetriever().use {
            it.setDataSource(context, uri)
            it.embeddedPicture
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

    /** Alle Cover neu laden, etwa nach der Freigabe des Musikordners. */
    fun reloadAll() {
        without.evictAll()
        cache.evictAll()
        generation++
    }

    /** Sichtbare Cover neu laden, sobald der MediaStore die geänderten Dateien kennt. */
    fun refresh(uris: Collection<Uri>) {
        uris.forEach(::invalidate)
        generation++
    }
}
