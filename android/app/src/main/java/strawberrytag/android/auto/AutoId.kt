package strawberrytag.android.auto

import java.net.URLDecoder
import java.net.URLEncoder
import java.security.MessageDigest

/** Kennungen der Einträge im Auto-Menü: Teile mit `/` getrennt. Statt Namen steht darin ihr [key], so bleiben sie kurz. */
object AutoId {
    const val ROOT = "root"
    const val START = "start"
    const val MUSIC = "music"
    const val WORKS = "works"
    const val RADIO = "radio"

    /** Ein Sender aus den Favoriten. */
    const val STATION = "station"

    /** Ordner vom eigenen Server, z. B. `server/album/<ID>`. */
    const val SERVER = "server"

    /** Ein Titel vom Server mit seiner Liste und der Stelle darin: `server-play/album/<ID>/3/<Titel-ID>`. */
    const val SERVER_PLAY = "server-play"

    /** Alle Einträge einer Art, z. B. `list/albums`; bei langen Listen folgen Buchstabe und Teil. */
    const val LIST = "list"
    const val ALBUM = "album"
    const val ARTIST = "artist"
    const val GENRE = "genre"
    const val FOLDER = "folder"
    const val WORK = "work"
    const val PLAYLIST = "playlist"

    /** Ein Titel mit der Liste, aus der er stammt: `play/album/42/1001`. */
    const val PLAY = "play"
    const val RESUME = "resume"
    const val RESTART = "restart"
    const val PART = "part"

    /** Alle Musik in zufälliger Reihenfolge. */
    const val SHUFFLE = "shuffle"

    /** Hinweis statt Inhalt, z. B. bei fehlender Berechtigung. */
    const val NOTE = "note"

    fun of(vararg parts: String): String = of(parts.toList())

    fun of(parts: List<String>): String = parts.joinToString("/") { URLEncoder.encode(it, "UTF-8") }

    /** Kurze Kennung eines Namens. Namen können lang sein, und jeder Titel darunter trägt sie mit. */
    fun key(name: String): String =
        MessageDigest.getInstance("SHA-256").digest(name.toByteArray()).take(8).joinToString("") { "%02x".format(it) }

    /** Die Teile einer Kennung; leer, wenn sie nicht von hier stammt. */
    fun parts(id: String): List<String> =
        runCatching { id.split('/').map { URLDecoder.decode(it, "UTF-8") } }.getOrDefault(emptyList())
}
