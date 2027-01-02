package strawberrytag.android.auto

import android.content.ContentProvider
import android.content.ContentResolver
import android.content.ContentUris
import android.content.ContentValues
import android.content.Context
import android.content.Intent
import android.database.Cursor
import android.graphics.Bitmap
import android.net.Uri
import android.os.ParcelFileDescriptor
import android.provider.MediaStore
import java.io.FileNotFoundException
import kotlinx.coroutines.runBlocking
import strawberrytag.android.BuildConfig
import strawberrytag.android.data.Artwork
import strawberrytag.android.playback.ForeignControllers
import strawberrytag.android.radio.RadioImages
import strawberrytag.android.server.ServerAccess

/**
 * Cover für die Listen in Android Auto, das nur `content://`-Adressen liest. Nur lesend und nicht exportiert:
 * Zugriff hat allein, wer eine Freigabe bekommt, siehe [allow].
 */
class CoverProvider : ContentProvider() {
    override fun onCreate() = true

    override fun getType(uri: Uri): String? = if (songId(uri.pathSegments) != null || stationId(uri.pathSegments) != null || serverId(uri.pathSegments) != null) TYPE else null

    override fun openFile(uri: Uri, mode: String): ParcelFileDescriptor {
        val context = context
        val id = songId(uri.pathSegments)
        val station = stationId(uri.pathSegments)
        val server = serverId(uri.pathSegments)
        if (mode != "r" || context == null || (id == null && station == null && server == null)) throw FileNotFoundException()
        val cover = runBlocking {
            if (id != null) Artwork.load(context, ContentUris.withAppendedId(MediaStore.Audio.Media.EXTERNAL_CONTENT_URI, id), SIZE_PX)
            else if (station != null) RadioImages.load(context, station, SIZE_PX)
            else ServerAccess.coverUri(server!!)?.let { Artwork.load(context, it, SIZE_PX) }
        } ?: throw FileNotFoundException()
        return openPipeHelper(uri, TYPE, null, cover) { output, _, _, _, bitmap ->
            // Bricht der Empfänger ab, etwa beim schnellen Blättern, ist das kein Fehler.
            runCatching { ParcelFileDescriptor.AutoCloseOutputStream(output).use { bitmap?.compress(Bitmap.CompressFormat.JPEG, 85, it) } }
        }
    }

    override fun query(uri: Uri, projection: Array<out String>?, selection: String?, args: Array<out String>?, order: String?): Cursor? = null
    override fun insert(uri: Uri, values: ContentValues?): Uri? = null
    override fun delete(uri: Uri, selection: String?, args: Array<out String>?): Int = 0
    override fun update(uri: Uri, values: ContentValues?, selection: String?, args: Array<out String>?): Int = 0

    companion object {
        private const val AUTHORITY = BuildConfig.APPLICATION_ID + ".cover"
        private const val SONG = "song"
        private const val TYPE = "image/jpeg"

        /** Reicht für die Kacheln und hält die Übertragung klein. */
        private const val SIZE_PX = 320

        private const val STATION = "station"
        private const val SERVER = "server"

        private fun base(kind: String): Uri.Builder = Uri.Builder().scheme(ContentResolver.SCHEME_CONTENT).authority(AUTHORITY).appendPath(kind)

        /** Adresse des Covers; nach dem Ändern von Covern eine neue, damit das Auto nicht das alte Bild zeigt. */
        fun uri(songId: Long): Uri = base(SONG).appendPath(songId.toString()).appendQueryParameter("v", Artwork.generation.toString()).build()

        /** Senderbild eines Favoriten; die Adresse des Bildes steht nicht darin. */
        fun stationUri(id: String): Uri = base(STATION).appendPath(id).build()

        internal fun stationId(path: List<String>): String? = path.takeIf { it.size == 2 && it[0] == STATION }?.get(1)?.ifEmpty { null }

        /** Cover vom eigenen Server; nur dessen ID, keine Adresse und keine Zugangsdaten. */
        fun serverUri(coverId: String): Uri = base(SERVER).appendPath(coverId).build()

        internal fun serverId(path: List<String>): String? = path.takeIf { it.size == 2 && it[0] == SERVER }?.get(1)?.ifEmpty { null }

        /** Genau `song/<Zahl>`, sonst null. */
        internal fun songId(path: List<String>): Long? =
            path.takeIf { it.size == 2 && it[0] == SONG }?.get(1)?.takeIf { id -> id.all { it in '0'..'9' } }?.toLongOrNull()

        /** Erlaubt der geprüften Android-Auto-App, die Cover zu lesen. */
        fun allow(context: Context) = listOf(SONG, STATION, SERVER).forEach {
            context.grantUriPermission(
                ForeignControllers.ANDROID_AUTO, base(it).build(), Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_PREFIX_URI_PERMISSION,
            )
        }
    }
}
