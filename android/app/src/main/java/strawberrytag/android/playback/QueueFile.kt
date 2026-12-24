package strawberrytag.android.playback

import android.content.Context
import android.net.Uri
import android.os.Bundle
import android.util.AtomicFile
import android.util.Log
import androidx.media3.common.MediaItem
import androidx.media3.common.MediaMetadata
import androidx.media3.common.Player
import java.io.File
import org.json.JSONArray
import org.json.JSONObject

/**
 * Warteschlange, aktueller Titel und Stelle über das Beenden der App hinaus.
 * `warteschlange.json` im App-Speicher (ohne Android-Cloud-Sicherung, siehe `data_extraction_rules.xml`).
 * Gespeichert werden nur Adresse und Angaben der Titel, wie sie `Song.toMediaItem()` setzt, keine Zugangsdaten.
 */
class QueueFile(context: Context) {
    private val file = AtomicFile(File(context.filesDir, FILE_NAME))

    data class Saved(
        val items: List<MediaItem>,
        val index: Int,
        val positionMs: Long,
        val shuffle: Boolean,
        val repeatMode: Int,
    )

    fun read(): Saved? = try {
        if (!file.baseFile.exists()) null else fromJson(JSONObject(String(file.readFully(), Charsets.UTF_8)))
    } catch (e: Exception) {
        Log.w(TAG, "Warteschlange nicht lesbar", e)
        null
    }

    private var writtenItems: List<MediaItem> = emptyList()
    private var writtenItemsJson = "[]"

    /**
     * Bei tausenden Titeln dauert das Umwandeln Sekunden, deshalb nicht auf dem Hauptthread aufrufen, außer beim Beenden.
     * Die Titel werden nur neu umgewandelt, wenn sie sich geändert haben, sonst nur Stelle und Einstellungen.
     */
    @Synchronized fun write(saved: Saved) {
        if (saved.items != writtenItems) {
            writtenItemsJson = itemsToJson(saved.items).toString()
            writtenItems = saved.items
        }
        val head = headToJson(saved).toString().dropLast(1)
        write("$head,\"items\":$writtenItemsJson}".toByteArray(Charsets.UTF_8))
    }

    private fun write(bytes: ByteArray) {
        val out = try { file.startWrite() } catch (e: Exception) { Log.w(TAG, "Warteschlange nicht schreibbar", e); return }
        try {
            out.write(bytes)
            file.finishWrite(out)
        } catch (e: Exception) {
            file.failWrite(out)
            Log.w(TAG, "Warteschlange nicht schreibbar", e)
        }
    }

    @Synchronized fun delete() = file.delete()

    companion object {
        private const val TAG = "QueueFile"
        private const val FILE_NAME = "warteschlange.json"
        private const val VERSION = 1

        /** Stand des Players; muss auf dem Thread des Players aufgerufen werden. */
        fun snapshot(player: Player): Saved = Saved(
            items = (0 until player.mediaItemCount).map(player::getMediaItemAt),
            index = player.currentMediaItemIndex,
            positionMs = player.currentPosition.coerceAtLeast(0),
            shuffle = player.shuffleModeEnabled,
            repeatMode = player.repeatMode,
        )

        private fun headToJson(saved: Saved) = JSONObject()
            .put("version", VERSION)
            .put("index", saved.index)
            .put("position_ms", saved.positionMs)
            .put("shuffle", saved.shuffle)
            .put("repeat_mode", saved.repeatMode)

        private fun itemsToJson(items: List<MediaItem>) = JSONArray().also { array ->
            items.forEach { array.put(itemToJson(it)) }
        }

        /** Einträge ohne Adresse werden ausgelassen; der Index zeigt danach weiter auf denselben Titel, sonst auf den Anfang. */
        fun fromJson(o: JSONObject): Saved? {
            if (o.optInt("version") != VERSION) return null
            val array = o.optJSONArray("items") ?: return null
            val savedIndex = o.optInt("index", 0)
            var index = 0
            var found = false
            val items = ArrayList<MediaItem>(array.length())
            for (i in 0 until array.length()) {
                val item = array.optJSONObject(i)?.let(::itemFromJson) ?: continue
                if (i == savedIndex) {
                    index = items.size
                    found = true
                }
                items += item
            }
            if (items.isEmpty()) return null
            return Saved(
                items = items,
                index = index,
                positionMs = if (found) o.optLong("position_ms").coerceAtLeast(0) else 0,
                shuffle = o.optBoolean("shuffle"),
                repeatMode = o.optInt("repeat_mode", Player.REPEAT_MODE_OFF).takeIf {
                    it == Player.REPEAT_MODE_OFF || it == Player.REPEAT_MODE_ONE || it == Player.REPEAT_MODE_ALL
                } ?: Player.REPEAT_MODE_OFF,
            )
        }

        private fun itemToJson(item: MediaItem): JSONObject {
            val m = item.mediaMetadata
            val uri = item.localConfiguration?.uri?.toString().orEmpty()
            // Von anderen Apps geöffnete Dateien (Medien-ID = Adresse) gelten nur, solange deren Freigabe besteht, sie werden ohne Adresse gespeichert und beim Lesen ausgelassen.
            val o = JSONObject()
                .put("id", item.mediaId)
                .put("uri", if (item.mediaId == uri) "" else uri)
            m.title?.let { o.put("title", it.toString()) }
            m.artist?.let { o.put("artist", it.toString()) }
            m.albumTitle?.let { o.put("album", it.toString()) }
            m.albumArtist?.let { o.put("album_artist", it.toString()) }
            m.genre?.let { o.put("genre", it.toString()) }
            m.trackNumber?.let { o.put("track", it) }
            m.discNumber?.let { o.put("disc", it) }
            m.releaseYear?.let { o.put("year", it) }
            m.artworkUri?.let { o.put("artwork_uri", it.toString()) }
            m.extras?.let { extras ->
                val e = JSONObject()
                for (key in extras.keySet()) {
                    if (key == EXTRA_ENQUEUED_ID || key == EXTRA_PLAY_NEXT) continue
                    @Suppress("DEPRECATION")
                    when (val v = extras.get(key)) {
                        is String, is Boolean, is Int, is Long -> e.put(key, JSONObject().put("type", typeOf(v)).put("value", v))
                    }
                }
                if (e.length() > 0) o.put("extras", e)
            }
            return o
        }

        private fun typeOf(v: Any) = when (v) {
            is String -> "s"
            is Boolean -> "b"
            is Int -> "i"
            else -> "l"
        }

        private fun itemFromJson(o: JSONObject): MediaItem? {
            val uri = o.optString("uri").takeIf { it.isNotEmpty() } ?: return null
            val meta = MediaMetadata.Builder()
                .setTitle(o.optStringOrNull("title"))
                .setArtist(o.optStringOrNull("artist"))
                .setAlbumTitle(o.optStringOrNull("album"))
                .setAlbumArtist(o.optStringOrNull("album_artist"))
                .setGenre(o.optStringOrNull("genre"))
                .setTrackNumber(o.optIntOrNull("track"))
                .setDiscNumber(o.optIntOrNull("disc"))
                .setReleaseYear(o.optIntOrNull("year"))
                .setArtworkUri(o.optStringOrNull("artwork_uri")?.let(Uri::parse))
                .setIsPlayable(true)
                .setIsBrowsable(false)
            o.optJSONObject("extras")?.let { e ->
                val bundle = Bundle()
                for (key in e.keys()) {
                    val entry = e.optJSONObject(key) ?: continue
                    when (entry.optString("type")) {
                        "s" -> bundle.putString(key, entry.optString("value"))
                        "b" -> bundle.putBoolean(key, entry.optBoolean("value"))
                        "i" -> bundle.putInt(key, entry.optInt("value"))
                        "l" -> bundle.putLong(key, entry.optLong("value"))
                    }
                }
                meta.setExtras(bundle)
            }
            return MediaItem.Builder()
                .setMediaId(o.optString("id").ifEmpty { uri })
                .setUri(uri)
                .setMediaMetadata(meta.build())
                .build()
        }

        private fun JSONObject.optStringOrNull(key: String): String? = if (has(key) && !isNull(key)) optString(key) else null
        private fun JSONObject.optIntOrNull(key: String): Int? = if (has(key) && !isNull(key)) optInt(key) else null
    }
}
