package strawberrytag.android.data

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.provider.DocumentsContract
import android.provider.DocumentsContract.Document
import android.provider.MediaStore
import android.util.LruCache
import androidx.core.content.edit
import androidx.core.net.toUri
import java.text.Normalizer

/**
 * Cover-Bilddateien neben der Musik (`cover.gif`, `front.webp` …) nach denselben Regeln wie am Desktop.
 *
 * Die Berechtigung für Musik umfasst keine Bilder. Deshalb gibt der Nutzer den Musikordner einmal über die Ordnerauswahl
 * des Systems frei, nur zum Lesen. Ohne Freigabe bleibt es bei den Vorschaubildern des Systems, das nur JPEG und PNG findet.
 */
object AlbumFolder {
    /** Eine Bilddatei im Ordner; [id] ist die Dokument-ID. */
    data class Image(val id: String, val name: String, val size: Long, val modified: Long)

    /** Das Cover eines Ordners; [systemMayDiffer]: Das System zeigt womöglich ein anderes Bild aus dem Ordner. */
    class Cover(val image: Image, val systemMayDiffer: Boolean)

    private class Listing(val images: List<Image>, val cover: Cover?, val readAt: Long)

    private const val PREFS = "strawberrytag"
    private const val KEY_TREE = "cover_folder"
    private const val AUTHORITY = "com.android.externalstorage.documents"
    private const val PRIMARY = "primary"

    private val EXTENSIONS = setOf("jpg", "jpeg", "png", "gif", "webp", "avif", "jxl")

    /** Wichtigstes zuerst, Vorgabe des Desktops. */
    private val PATTERNS = listOf("front", "cover")

    /** So lange gilt der gelesene Ordnerinhalt; neue Bilder erscheinen spätestens danach. */
    private const val LISTING_MS = 60_000L

    /** Mehr Bilder werden für den Größenvergleich nicht gelesen, etwa in einem Ordner mit eingescannten Heften. */
    private const val MAX_COMPARED = 12

    private const val MAX_LISTED = 2000

    private val listings = LruCache<String, Listing>(200)

    private fun prefs(context: Context) = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)

    /** Der freigegebene Ordner, oder null, auch wenn die Freigabe inzwischen entzogen wurde. */
    fun tree(context: Context): Uri? {
        val uri = prefs(context).getString(KEY_TREE, null)?.toUri() ?: return null
        return uri.takeIf { context.contentResolver.persistedUriPermissions.any { it.uri == uri && it.isReadPermission } }
    }

    /** Pfad des Ordners im Speicher, für die Anzeige. */
    fun name(tree: Uri): String = runCatching { DocumentsContract.getTreeDocumentId(tree) }.getOrNull()?.substringAfter(':').orEmpty()

    /** Ob [tree] im Speicher des Geräts liegt und einer der [folders] (relative Pfade der Musik) darin ist. */
    fun holdsMusic(tree: Uri, folders: Collection<String>): Boolean {
        if (tree.authority != AUTHORITY) return false
        val path = name(tree)
        return folders.any { inside(path, it.trim('/')) }
    }

    /** Merkt sich den Ordner; Cover werden danach neu geladen. */
    fun set(context: Context, tree: Uri) {
        context.contentResolver.takePersistableUriPermission(tree, Intent.FLAG_GRANT_READ_URI_PERMISSION)
        val old = prefs(context).getString(KEY_TREE, null)?.toUri()
        prefs(context).edit { putString(KEY_TREE, tree.toString()) }
        if (old != null && old != tree) release(context, old)
        listings.evictAll()
        Artwork.reloadAll()
    }

    fun clear(context: Context) {
        prefs(context).getString(KEY_TREE, null)?.toUri()?.let { release(context, it) }
        prefs(context).edit { remove(KEY_TREE) }
        listings.evictAll()
        Artwork.reloadAll()
    }

    private fun release(context: Context, tree: Uri) {
        // Mit Schreibrecht gehört die Freigabe auch dem Sync-Ordner, dann bleibt sie bestehen.
        if (context.contentResolver.persistedUriPermissions.any { it.uri == tree && it.isWritePermission }) return
        runCatching { context.contentResolver.releasePersistableUriPermission(tree, Intent.FLAG_GRANT_READ_URI_PERMISSION) }
    }

    /** Das Cover aus dem Ordner des Titels [song] im MediaStore, oder null. Nicht im Hauptthread aufrufen. */
    fun find(context: Context, song: Uri): Cover? {
        if (song.authority != MediaStore.AUTHORITY) return null
        val tree = tree(context) ?: return null
        return runCatching {
            val folder = folderId(context, song)?.takeIf { inTree(DocumentsContract.getTreeDocumentId(tree), it) } ?: return null
            cover(context, tree, folder)
        }.getOrNull()
    }

    /** Unveränderte Bilddaten, oder null, wenn die Datei zu groß oder nicht lesbar ist. */
    fun read(context: Context, image: Image): ByteArray? {
        val tree = tree(context) ?: return null
        return read(context, tree, image)
    }

    private fun read(context: Context, tree: Uri, image: Image): ByteArray? {
        if (image.size > ImageData.MAX_BYTES) return null
        return runCatching {
            context.contentResolver.openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree, image.id))?.use { ImageData.readLimited(it) }
        }.getOrNull()
    }

    private fun cover(context: Context, tree: Uri, folder: String): Cover? {
        val key = "$tree|$folder"
        val now = System.currentTimeMillis()
        val known = listings.get(key)
        if (known != null && now - known.readAt in 0 until LISTING_MS) return known.cover
        val images = list(context, tree, folder)
        val cover = if (known != null && known.images == images) known.cover else {
            pick(images) { image ->
                read(context, tree, image)?.let(ImageData::bounds)?.let { (w, h) -> w.toLong() * h } ?: 0
            }?.let { Cover(it, systemMayDiffer(images, it)) }
        }
        listings.put(key, Listing(images, cover, now))
        return cover
    }

    private fun list(context: Context, tree: Uri, folder: String): List<Image> {
        val columns = arrayOf(Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED, Document.COLUMN_MIME_TYPE)
        return context.contentResolver.query(DocumentsContract.buildChildDocumentsUriUsingTree(tree, folder), columns, null, null, null)?.use {
            buildList {
                while (size < MAX_LISTED && it.moveToNext()) {
                    val name = it.getString(1).orEmpty()
                    if (isImage(name) && it.getString(4) != Document.MIME_TYPE_DIR) add(Image(it.getString(0), name, it.getLong(2), it.getLong(3)))
                }
            }.sortedBy(Image::name)
        }.orEmpty()
    }

    private fun folderId(context: Context, song: Uri): String? {
        val columns = arrayOf(MediaStore.MediaColumns.VOLUME_NAME, MediaStore.MediaColumns.RELATIVE_PATH)
        return context.contentResolver.query(song, columns, null, null, null)?.use {
            if (it.moveToFirst()) documentId(it.getString(0), it.getString(1)) else null
        }
    }

    // --- Regeln, ohne Android prüfbar ---

    /** Dokument-ID eines Ordners aus den Angaben des MediaStore; der nennt SD-Karten in Kleinbuchstaben. */
    internal fun documentId(volume: String?, relativePath: String?): String? {
        if (volume.isNullOrEmpty() || relativePath == null) return null
        val root = if (volume == MediaStore.VOLUME_EXTERNAL_PRIMARY) PRIMARY else volume.uppercase()
        return "$root:${relativePath.trim('/')}"
    }

    /** Ob der Ordner [folder] der freigegebene Ordner [tree] ist oder darin liegt. */
    internal fun inTree(tree: String, folder: String): Boolean =
        tree.substringBefore(':') == folder.substringBefore(':') && inside(tree.substringAfter(':', ""), folder.substringAfter(':', ""))

    private fun inside(parent: String, path: String) = parent.isEmpty() || path == parent || path.startsWith("$parent/")

    /** Versteckte Dateien zählen nicht, wie am Desktop. */
    internal fun isImage(name: String): Boolean = !name.startsWith('.') && name.substringAfterLast('.', "").lowercase() in EXTENSIONS

    /**
     * Das beste Bild: zuerst Namen mit „front“, dann mit „cover“, sonst alle, jeweils das größte lesbare.
     * [pixels] liefert die Bildfläche, 0 bei nicht lesbaren Bildern, und wird nur bei mehreren Bildern gefragt.
     */
    internal fun pick(images: List<Image>, pixels: (Image) -> Long): Image? {
        if (images.size <= 1) return images.firstOrNull()
        val sizes = HashMap<String, Long>()
        fun biggest(list: List<Image>) = list.take(MAX_COMPARED).filter { sizes.getOrPut(it.id) { pixels(it) } > 0 }.maxByOrNull { sizes.getValue(it.id) }
        for (pattern in PATTERNS) {
            biggest(images.filter { Normalizer.normalize(it.name, Normalizer.Form.NFC).contains(pattern, ignoreCase = true) })?.let { return it }
        }
        return biggest(images)
    }

    /** Das System nimmt irgendein `.jpg` oder `.png`; sicher dasselbe ist es nur, wenn es kein zweites gibt. */
    internal fun systemMayDiffer(images: List<Image>, cover: Image): Boolean {
        val seen = images.filter { it.name.lowercase().let { name -> name.endsWith(".jpg") || name.endsWith(".png") } }
        return seen.isNotEmpty() && seen.singleOrNull() != cover
    }
}
