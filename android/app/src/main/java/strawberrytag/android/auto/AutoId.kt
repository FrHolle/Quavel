package strawberrytag.android.auto

import java.net.URLDecoder
import java.net.URLEncoder

/** Kennungen der Einträge im Auto-Menü: Teile mit `/` getrennt, Namen darin verschlüsselt, weil sie selbst `/` enthalten können („AC/DC“). */
object AutoId {
    const val ROOT = "root"
    const val START = "start"
    const val MUSIC = "music"
    const val WORKS = "works"

    /** Alle Einträge einer Art, z. B. `list/albums`; bei langen Listen folgen Buchstabe und Teil. */
    const val LIST = "list"
    const val ALBUM = "album"
    const val ARTIST = "artist"
    const val GENRE = "genre"
    const val FOLDER = "folder"
    const val WORK = "work"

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

    /** Die Teile einer Kennung; leer, wenn sie nicht von hier stammt. */
    fun parts(id: String): List<String> =
        runCatching { id.split('/').map { URLDecoder.decode(it, "UTF-8") } }.getOrDefault(emptyList())
}
