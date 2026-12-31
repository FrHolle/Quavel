package strawberrytag.android.data

import java.net.URLDecoder
import java.nio.ByteBuffer
import java.nio.charset.CharacterCodingException
import java.nio.charset.Charset

/** Playlists als M3U-Datei, geschrieben in UTF-8 (`.m3u8`) mit Länge, Interpret und Titel. */
object M3u {
    /** Eintrag einer Datei; Länge, Titel und Interpret fehlen bei einfachen Dateien. */
    data class Line(val path: String, val title: String = "", val artist: String = "", val durationMs: Long = 0)

    /** [folder]: Ordner der Datei ab dem Speicher, dann stehen die Pfade relativ dazu; null, wenn er nicht bekannt ist. */
    fun write(songs: List<Song>, folder: String?): String = buildString {
        append("#EXTM3U\n")
        for (song in songs) {
            val name = listOf(song.artist, song.title).filter { it.isNotBlank() }.joinToString(" - ")
            append("#EXTINF:").append(song.durationMs / 1000).append(',').append(oneLine(name)).append('\n')
            val path = oneLine(if (folder == null) song.path else relative(song.path, folder))
            // Eine Zeile mit # am Anfang wäre ein Kommentar.
            append(if (path.startsWith('#')) "./$path" else path).append('\n')
        }
    }

    fun read(data: ByteArray): List<Line> {
        val lines = ArrayList<Line>()
        var info = Line("")
        for (raw in decode(data).removePrefix("\uFEFF").lineSequence()) {
            val line = raw.trim()
            when {
                line.isEmpty() -> Unit
                line.startsWith("#EXTINF:", ignoreCase = true) -> info = info(line.substring(8))
                line.startsWith('#') -> Unit
                else -> {
                    lines += info.copy(path = path(line))
                    info = Line("")
                }
            }
        }
        return lines
    }

    private fun info(text: String): Line {
        val seconds = text.takeWhile { it.isDigit() }.toLongOrNull()?.coerceAtMost(1_000_000) ?: 0
        val name = text.substringAfter(',', "").trim()
        val artist = name.substringBefore(" - ", "")
        return Line("", if (artist.isEmpty()) name else name.substringAfter(" - "), artist, seconds * 1000)
    }

    private fun path(line: String): String {
        val path = if (!line.startsWith("file:", ignoreCase = true)) line
        // Ein Plus steht in Adressen von Dateien für sich selbst.
        else runCatching { URLDecoder.decode(line.substring(5).replace("+", "%2B"), "UTF-8") }.getOrDefault(line.substring(5))
        return path.replace('\\', '/')
    }

    /** UTF-8, sonst Windows-1252 wie bei vielen alten `.m3u`-Dateien. */
    private fun decode(data: ByteArray): String = try {
        Charsets.UTF_8.newDecoder().decode(ByteBuffer.wrap(data)).toString()
    } catch (_: CharacterCodingException) {
        String(data, Charset.forName("windows-1252"))
    }

    private fun oneLine(text: String) = text.replace('\n', ' ').replace('\r', ' ')

    internal fun relative(path: String, folder: String): String {
        val from = folder.split('/').filter { it.isNotEmpty() }
        val to = path.split('/')
        val common = from.zip(to.dropLast(1)).takeWhile { it.first == it.second }.size
        return (List(from.size - common) { ".." } + to.drop(common)).joinToString("/")
    }
}
