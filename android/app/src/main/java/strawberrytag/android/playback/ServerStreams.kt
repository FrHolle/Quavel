package strawberrytag.android.playback

import android.content.Context
import android.graphics.Bitmap
import android.net.Uri
import androidx.media3.common.util.BitmapLoader
import androidx.media3.common.util.UnstableApi
import androidx.media3.datasource.DataSource
import androidx.media3.datasource.DataSourceBitmapLoader
import androidx.media3.datasource.DataSpec
import androidx.media3.datasource.DefaultDataSource
import androidx.media3.datasource.DefaultHttpDataSource
import androidx.media3.datasource.ResolvingDataSource
import com.google.common.util.concurrent.ListenableFuture
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.guava.future
import strawberrytag.android.BuildConfig
import strawberrytag.android.data.AnimatedImage
import strawberrytag.android.data.ImageData
import strawberrytag.android.server.ServerAccess
import java.io.IOException

/**
 * Wiedergabe und Cover für Titel vom eigenen Server. Die Medien-Sitzung kennt nur `strawberrytag-server://`-Adressen ohne
 * Zugangsdaten; erst beim Öffnen des Datenstroms wird daraus die Adresse mit Anmeldung, die nur im Player-Thread lebt.
 */
@UnstableApi
object ServerStreams {

    fun dataSourceFactory(context: Context): DataSource.Factory {
        val http = DefaultHttpDataSource.Factory()
            .setUserAgent("Quavel-Android/${BuildConfig.VERSION_NAME}")
            // Kein Wechsel von HTTPS zu HTTP bei Weiterleitungen.
            .setAllowCrossProtocolRedirects(false)
            .setConnectTimeoutMs(15000)
            .setReadTimeoutMs(30000)
        return ResolvingDataSource.Factory(DefaultDataSource.Factory(context, http), Resolver)
    }

    private object Resolver : ResolvingDataSource.Resolver {
        override fun resolveDataSpec(dataSpec: DataSpec): DataSpec {
            val id = ServerAccess.trackId(dataSpec.uri) ?: return dataSpec
            val client = ServerAccess.client() ?: throw IOException("Die Server-Anbindung ist ausgeschaltet")
            val url = Uri.parse(client.streamUrl(id, if (ServerAccess.wantsOriginal(dataSpec.uri)) 0 else ServerAccess.currentMaxBitRate()))
            if (url.scheme != "https") throw IOException("Nur HTTPS ist erlaubt")
            return dataSpec.withUri(url)
        }

        /** Gemeldete Adressen (Ereignisse, Fehler) ohne Anfrage, also ohne Benutzername und Token. */
        override fun resolveReportedUri(uri: Uri): Uri =
            if (uri.getQueryParameter("t") != null || uri.getQueryParameter("p") != null) uri.buildUpon().clearQuery().build() else uri
    }

    fun bitmapLoader(context: Context, scope: CoroutineScope): BitmapLoader = ServerBitmapLoader(scope, DataSourceBitmapLoader.Builder(context).build())

    private class ServerBitmapLoader(private val scope: CoroutineScope, private val fallback: BitmapLoader) : BitmapLoader {
        override fun supportsMimeType(mimeType: String): Boolean =
            mimeType == "image/jxl" || mimeType == "image/avif" || fallback.supportsMimeType(mimeType)

        /** Cover für Benachrichtigung und Sperrbildschirm; was Android nicht liest, dekodiert die App. */
        override fun decodeBitmap(data: ByteArray): ListenableFuture<Bitmap> =
            if (AnimatedImage.isJxl(data) || AnimatedImage.isAvif(data)) {
                scope.future(Dispatchers.Default) { ImageData.decode(data, 512) ?: throw IOException("Cover nicht lesbar") }
            } else {
                fallback.decodeBitmap(data)
            }

        override fun loadBitmap(uri: Uri): ListenableFuture<Bitmap> =
            if (ServerAccess.isServerUri(uri)) {
                scope.future(Dispatchers.IO) { ServerAccess.cover(uri, 512) ?: throw IOException("Kein Cover") }
            } else {
                fallback.loadBitmap(uri)
            }
    }
}
