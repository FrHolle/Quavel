package strawberrytag.android.tagging

import org.jaudiotagger.tag.reference.GenreTypes
import java.io.EOFException
import java.nio.ByteBuffer
import java.nio.channels.SeekableByteChannel

/**
 * Liest die Tags direkt aus der Datei: MP3 (ID3v2, ID3v1), Ogg (Opus, Vorbis, FLAC), FLAC und MP4.
 *
 * Android übergeht beim Einlesen einiges, etwa das Jahr in ID3v2.4 und Opus. Cover und Ton werden übersprungen,
 * deshalb geht es auch für eine ganze Bibliothek schnell. Die Werte entsprechen denen des Desktop-Quavel (TagLib).
 */
object TagReader {
    /** Längere Texte gelten als beschädigt und werden übergangen. */
    private const val MAX_TEXT = 1 shl 20
    private const val MAX_TAG = 64 shl 20
    private const val SEPARATOR = " / "

    /**
     * Die vorhandenen Felder mit den Namen der Tag-Tabelle, oder null, wenn das Format nicht unterstützt wird.
     * Ohne Tags ist das Ergebnis leer. Eine beschädigte Datei löst eine Ausnahme aus.
     */
    fun read(channel: SeekableByteChannel, mp3: Boolean): Map<String, String>? {
        val src = Source(channel)
        if (src.size < 12) return null
        val head = src.bytes(0, 12)
        return when {
            head.startsWith("OggS") -> ogg(src)
            head.startsWith("fLaC") -> flac(src, 0)
            head.startsWith("ftyp", 4) -> mp4(src)
            head.startsWith("ID3") -> {
                val end = 10L + syncsafe(head, 6) + if (head[5].toInt() and 0x10 != 0) 10 else 0
                when {
                    end + 4 <= src.size && src.bytes(end, 4).startsWith("fLaC") -> flac(src, end)
                    mp3 -> id3v1(src, id3v2(src, head))
                    else -> null
                }
            }
            mp3 -> id3v1(src, emptyMap())
            else -> null
        }?.filterValues { it.isNotBlank() }
    }

    /** Jahr aus einem Datum wie „2016“ oder „2016-05-01“, sonst 0. */
    fun year(value: String?): Int = value.orEmpty().trim().take(4).takeIf { it.length == 4 }?.toIntOrNull()?.coerceAtLeast(0) ?: 0

    /** Nummer aus „3“ oder „3/12“, sonst 0. */
    fun number(value: String?): Int = value.orEmpty().substringBefore('/').trim().toIntOrNull()?.coerceAtLeast(0) ?: 0

    // ID3

    private val id3Fields = mapOf(
        "TIT2" to "title", "TPE1" to "artist", "TALB" to "album", "TPE2" to "albumartist", "TCON" to "genre",
        "TCOM" to "composer", "TRCK" to "track", "TPOS" to "disc", "TDRC" to "year", "TYER" to "TYER",
        // ID3v2.2
        "TT2" to "title", "TP1" to "artist", "TAL" to "album", "TP2" to "albumartist", "TCO" to "genre",
        "TCM" to "composer", "TRK" to "track", "TPA" to "disc", "TYE" to "TYER",
    )

    private fun id3v2(file: Source, head: ByteArray): Map<String, String> {
        val version = head[3].toInt()
        if (version !in 2..4) return emptyMap()
        val flags = head[5].toInt()
        var src = file
        var pos = 10L
        var end = minOf(10L + syncsafe(head, 6), file.size)
        // Vor ID3v2.4 gilt die Unsynchronisation für das ganze Tag, die Größen darin zählen ohne sie.
        if (version < 4 && flags and 0x80 != 0) {
            if (end > MAX_TAG) return emptyMap()
            src = Source(removeUnsync(file.bytes(10, (end - 10).toInt())))
            pos = 0
            end = src.size
        }
        if (version > 2 && flags and 0x40 != 0 && pos + 4 <= end) {
            val b = src.bytes(pos, 4)
            pos += if (version == 4) syncsafe(b, 0) else int32(b, 0) + 4L
        }

        val headerSize = if (version == 2) 6 else 10
        val idSize = if (version == 2) 3 else 4
        val result = HashMap<String, String>()
        while (pos + headerSize < end) {
            val h = src.bytes(pos, headerSize)
            if (!isFrameId(h, idSize)) break
            val size = when (version) {
                2 -> (h[3].u shl 16 or (h[4].u shl 8) or h[5].u).toLong()
                3 -> int32(h, 4)
                else -> frameSize24(src, h, pos, end)
            }
            val body = pos + headerSize
            pos = body + size
            if (size <= 0) continue
            if (pos > end) break
            val field = id3Fields[String(h, 0, idSize, Charsets.ISO_8859_1)] ?: continue
            if (size > MAX_TEXT || field in result) continue
            val data = frameData(src.bytes(body, size.toInt()), version, if (version == 2) 0 else h[9].toInt()) ?: continue
            val texts = id3Text(data)
            result[field] = if (field == "genre") genre(texts) else texts.joinToString(SEPARATOR)
        }
        result.remove("TYER")?.let { if (year(result["year"]) == 0) result["year"] = it }
        return result
    }

    /** Größe in ID3v2.4; manche Programme schreiben sie fälschlich wie in ID3v2.3. */
    private fun frameSize24(src: Source, h: ByteArray, pos: Long, end: Long): Long {
        val plain = int32(h, 4)
        if ((4..7).any { h[it] < 0 }) return plain
        val safe = syncsafe(h, 4)
        if (safe == plain || fits(src, pos + 10 + safe, end) || !fits(src, pos + 10 + plain, end)) return safe
        return plain
    }

    private fun fits(src: Source, next: Long, end: Long): Boolean = when {
        next == end -> true
        next + 4 > end -> false
        else -> src.bytes(next, 4).let { isFrameId(it, 4) || it.all { b -> b.toInt() == 0 } }
    }

    private fun isFrameId(b: ByteArray, size: Int) = (0 until size).all { b[it].toInt().toChar() in 'A'..'Z' || b[it].toInt().toChar() in '0'..'9' }

    /** Inhalt ohne Zusatzangaben, null wenn er komprimiert oder verschlüsselt ist. */
    private fun frameData(data: ByteArray, version: Int, flags: Int): ByteArray? {
        val v4 = version == 4
        if (flags and (if (v4) 0x0C else 0xC0) != 0) return null
        var skip = 0
        if (flags and (if (v4) 0x40 else 0x20) != 0) skip++
        if (v4 && flags and 0x01 != 0) skip += 4
        if (skip >= data.size) return null
        val rest = data.copyOfRange(skip, data.size)
        return if (v4 && flags and 0x02 != 0) removeUnsync(rest) else rest
    }

    private fun removeUnsync(data: ByteArray): ByteArray {
        val out = ByteArray(data.size)
        var n = 0
        for (i in data.indices) {
            if (i > 0 && data[i].toInt() == 0 && data[i - 1].toInt() == -1) continue
            out[n++] = data[i]
        }
        return out.copyOf(n)
    }

    private fun id3Text(data: ByteArray): List<String> {
        if (data.isEmpty()) return emptyList()
        val charset = when (data[0].toInt()) {
            0 -> Charsets.ISO_8859_1
            1 -> if (data.size > 2 && data[1].toInt() == -1 && data[2].toInt() == -2) Charsets.UTF_16LE else Charsets.UTF_16BE
            2 -> Charsets.UTF_16BE
            3 -> Charsets.UTF_8
            else -> return emptyList()
        }
        return String(data, 1, data.size - 1, charset).split('\u0000').map { it.trim('\uFEFF', ' ') }.filter { it.isNotEmpty() }
    }

    private val genreReference = Regex("""^\((\d+|RX|CR)\)""")

    /** ID3-Genres stehen als Text, als Nummer „17“ oder als Verweis „(17)“, auch „(17)Rock“. */
    private fun genre(texts: List<String>): String {
        val names = ArrayList<String>()
        for (text in texts) {
            var rest = text
            while (true) {
                val match = genreReference.find(rest) ?: break
                names += genreName(match.groupValues[1])
                rest = rest.substring(match.range.last + 1)
            }
            if (rest.isNotBlank()) names += genreName(rest)
        }
        return names.distinct().joinToString(SEPARATOR)
    }

    private fun genreName(value: String): String = when (value) {
        "RX" -> "Remix"
        "CR" -> "Cover"
        else -> value.toIntOrNull()?.let { GenreTypes.getInstanceOf().getValueForId(it) } ?: value
    }

    /** Ergänzt fehlende Felder aus dem alten Tag am Dateiende. */
    private fun id3v1(src: Source, tags: Map<String, String>): Map<String, String> {
        if (listOf("title", "artist", "album", "genre", "year", "track").all { !tags[it].isNullOrBlank() } || src.size < 128) return tags
        val b = src.bytes(src.size - 128, 128)
        if (!b.startsWith("TAG")) return tags
        fun text(from: Int, size: Int) = String(b, from, size, Charsets.ISO_8859_1).substringBefore('\u0000').trim()
        val old = HashMap<String, String>()
        old["title"] = text(3, 30)
        old["artist"] = text(33, 30)
        old["album"] = text(63, 30)
        old["year"] = text(93, 4)
        if (b[125].toInt() == 0 && b[126].toInt() != 0) old["track"] = b[126].u.toString()
        old["genre"] = if (b[127].u == 255) "" else GenreTypes.getInstanceOf().getValueForId(b[127].u).orEmpty()
        return old + tags.filterValues { it.isNotBlank() }
    }

    // Vorbis-Kommentare

    private val vorbisFields = mapOf(
        "TITLE" to "title", "ARTIST" to "artist", "ALBUM" to "album", "ALBUMARTIST" to "albumartist", "ALBUM ARTIST" to "albumartist",
        "GENRE" to "genre", "COMPOSER" to "composer", "TRACKNUMBER" to "track", "TRACKNUM" to "track", "DISCNUMBER" to "disc",
        "DATE" to "year", "YEAR" to "YEAR", "PERFORMER" to "performer", "GROUPING" to "grouping", "COMMENT" to "comment",
        "DESCRIPTION" to "DESCRIPTION", "LYRICS" to "lyrics", "UNSYNCEDLYRICS" to "UNSYNCEDLYRICS",
    )

    private fun flac(src: Source, start: Long): Map<String, String> {
        var pos = start + 4
        while (pos + 4 <= src.size) {
            val h = src.bytes(pos, 4)
            val size = h[1].u shl 16 or (h[2].u shl 8) or h[3].u
            if (h[0].toInt() and 0x7F == 4) return vorbisComments(FileInput(src, pos + 4))
            if (h[0] < 0) break
            pos += 4 + size
        }
        return emptyMap()
    }

    private fun ogg(src: Source): Map<String, String>? {
        val packets = OggPackets(src)
        val first = ByteArray(5).also { packets.readFully(it) }
        val prefix = when {
            first.startsWith("OpusH") -> 8 // OpusTags
            first.startsWith("vorb", 1) -> 7 // 3vorbis
            first.startsWith("Speex") -> 0
            first.startsWith("FLAC", 1) -> 4 // Kopf des Metadatenblocks
            else -> return null
        }
        packets.nextPacket()
        packets.skip(prefix.toLong())
        return vorbisComments(packets)
    }

    private fun vorbisComments(input: Input): Map<String, String> {
        input.skip(input.uint32le())
        val count = input.uint32le()
        val found = HashMap<String, MutableList<String>>()
        for (i in 0 until count) {
            val size = input.uint32le()
            // Erst nur den Namen lesen: Cover können viele Megabyte groß sein.
            val head = ByteArray(minOf(size, 32L).toInt()).also { input.readFully(it) }
            val eq = head.indexOf('='.code.toByte())
            val field = if (eq < 0) null else vorbisFields[String(head, 0, eq, Charsets.ISO_8859_1).uppercase()]
            if (field == null || size > MAX_TEXT) {
                input.skip(size - head.size)
                continue
            }
            val data = head.copyOf(size.toInt())
            input.readFully(data, head.size)
            val value = String(data, eq + 1, data.size - eq - 1, Charsets.UTF_8).trim()
            if (value.isNotEmpty()) found.getOrPut(field) { ArrayList() } += value
        }
        val single = setOf("track", "disc", "year", "YEAR", "lyrics", "UNSYNCEDLYRICS")
        val result = HashMap<String, String>()
        for ((field, values) in found) result[field] = if (field in single) values.first() else values.joinToString(SEPARATOR)
        for ((other, field) in listOf("YEAR" to "year", "DESCRIPTION" to "comment", "UNSYNCEDLYRICS" to "lyrics")) {
            result.remove(other)?.let { result.putIfAbsent(field, it) }
        }
        return result
    }

    // MP4

    private val mp4Fields = mapOf(
        "\u00A9nam" to "title", "\u00A9ART" to "artist", "\u00A9alb" to "album", "aART" to "albumartist", "\u00A9gen" to "genre",
        "gnre" to "genre", "\u00A9wrt" to "composer", "trkn" to "track", "disk" to "disc", "\u00A9day" to "year",
    )

    private class Atom(val name: String, val start: Long, val end: Long)

    private fun atoms(src: Source, from: Long, to: Long): Sequence<Atom> = sequence {
        var pos = from
        while (pos + 8 <= to) {
            val h = src.bytes(pos, 8)
            var size = int32(h, 0)
            var header = 8
            if (size == 1L && pos + 16 <= to) {
                size = ByteBuffer.wrap(src.bytes(pos + 8, 8)).long
                header = 16
            } else if (size == 0L) {
                size = to - pos
            }
            if (size < header || size > to - pos) break
            yield(Atom(String(h, 4, 4, Charsets.ISO_8859_1), pos + header, pos + size))
            pos += size
        }
    }

    private fun mp4(src: Source): Map<String, String> {
        fun child(parent: Atom, name: String) = atoms(src, parent.start, parent.end).firstOrNull { it.name == name }
        val moov = atoms(src, 0, src.size).firstOrNull { it.name == "moov" } ?: return emptyMap()
        val meta = child(moov, "udta")?.let { child(it, "meta") } ?: return emptyMap()
        // Vor dem Inhalt von „meta“ stehen Version und Flags, bei QuickTime nicht.
        val ilst = atoms(src, meta.start + 4, meta.end).firstOrNull { it.name == "ilst" } ?: child(meta, "ilst") ?: return emptyMap()
        val result = HashMap<String, String>()
        for (item in atoms(src, ilst.start, ilst.end)) {
            val field = mp4Fields[item.name] ?: continue
            if (field in result) continue
            val values = atoms(src, item.start, item.end)
                .filter { it.name == "data" && it.end - it.start in 9..MAX_TEXT.toLong() }
                .map { src.bytes(it.start + 8, (it.end - it.start - 8).toInt()) }
                .mapNotNull { mp4Value(item.name, it) }.toList()
            if (values.isNotEmpty()) result[field] = values.joinToString(SEPARATOR)
        }
        return result
    }

    private fun mp4Value(name: String, data: ByteArray): String? = when (name) {
        "trkn", "disk" -> if (data.size < 4) null else (data[2].u shl 8 or data[3].u).takeIf { it > 0 }?.toString()
        "gnre" -> if (data.size < 2) null else GenreTypes.getInstanceOf().getValueForId((data[0].u shl 8 or data[1].u) - 1)
        else -> String(data, Charsets.UTF_8).trim()
    }

    // Hilfen

    private val Byte.u: Int get() = toInt() and 0xFF

    private fun int32(b: ByteArray, at: Int): Long =
        (b[at].u.toLong() shl 24) or (b[at + 1].u.toLong() shl 16) or (b[at + 2].u.toLong() shl 8) or b[at + 3].u.toLong()

    private fun syncsafe(b: ByteArray, at: Int): Long =
        (0..3).fold(0L) { value, i -> (value shl 7) or (b[at + i].toLong() and 0x7F) }

    private fun ByteArray.startsWith(text: String, at: Int = 0): Boolean =
        size >= at + text.length && text.indices.all { this[at + it].toInt() == text[it].code }

    /** Lesen an beliebiger Stelle, mit einem kleinen Puffer gegen viele Einzelzugriffe. */
    private class Source(private val channel: SeekableByteChannel?, private var buffer: ByteArray, val size: Long) {
        constructor(channel: SeekableByteChannel) : this(channel, ByteArray(0), channel.size())
        constructor(data: ByteArray) : this(null, data, data.size.toLong())

        private var bufferStart = 0L

        fun bytes(at: Long, count: Int): ByteArray {
            if (at < 0 || count < 0 || at + count > size) throw EOFException()
            if (at < bufferStart || at + count > bufferStart + buffer.size) {
                val block = ByteBuffer.allocate(minOf(maxOf(count, BLOCK).toLong(), size - at).toInt())
                checkNotNull(channel).position(at)
                while (block.hasRemaining()) if (channel.read(block) < 0) throw EOFException()
                buffer = block.array()
                bufferStart = at
            }
            val from = (at - bufferStart).toInt()
            return buffer.copyOfRange(from, from + count)
        }

        private companion object {
            const val BLOCK = 16 * 1024
        }
    }

    private abstract class Input {
        abstract fun readFully(target: ByteArray, from: Int = 0)
        abstract fun skip(count: Long)
        fun uint32le(): Long {
            val b = ByteArray(4).also { readFully(it) }
            return (0..3).sumOf { (b[it].toLong() and 0xFF) shl (8 * it) }
        }
    }

    private class FileInput(private val src: Source, private var pos: Long) : Input() {
        override fun readFully(target: ByteArray, from: Int) {
            src.bytes(pos, target.size - from).copyInto(target, from)
            pos += target.size - from
        }

        override fun skip(count: Long) {
            pos += count
            if (pos > src.size) throw EOFException()
        }
    }

    /** Die Pakete des ersten Datenstroms; ein Paket kann über viele Seiten gehen. */
    private class OggPackets(private val src: Source) : Input() {
        private var nextPage = 0L
        private var serial: List<Byte>? = null
        private var lacing = ByteArray(0)
        private var segment = 0
        private var pos = 0L
        private var left = 0
        private var packetEnd = false

        /** Sorgt dafür, dass im Paket noch Bytes bereitstehen; false am Paketende. */
        private fun fill(): Boolean {
            while (left == 0) {
                if (packetEnd) return false
                if (segment == lacing.size) page()
                if (segment < lacing.size) {
                    left = lacing[segment++].toInt() and 0xFF
                    packetEnd = left < 255
                }
            }
            return true
        }

        private fun page() {
            while (true) {
                val h = src.bytes(nextPage, 27)
                if (String(h, 0, 4, Charsets.ISO_8859_1) != "OggS") throw EOFException()
                val table = src.bytes(nextPage + 27, h[26].toInt() and 0xFF)
                val start = nextPage + 27 + table.size
                nextPage = start + table.sumOf { it.toInt() and 0xFF }
                val id = h.slice(14..17)
                if (serial == null) serial = id
                if (id != serial) continue
                lacing = table
                segment = 0
                pos = start
                return
            }
        }

        fun nextPacket() {
            while (fill()) consume(left)
            packetEnd = false
        }

        private fun consume(count: Int) {
            pos += count
            left -= count
        }

        override fun readFully(target: ByteArray, from: Int) {
            var at = from
            while (at < target.size) {
                if (!fill()) throw EOFException()
                val n = minOf(left, target.size - at)
                src.bytes(pos, n).copyInto(target, at)
                consume(n)
                at += n
            }
        }

        override fun skip(count: Long) {
            var rest = count
            while (rest > 0) {
                if (!fill()) throw EOFException()
                val n = minOf(left.toLong(), rest).toInt()
                consume(n)
                rest -= n
            }
        }
    }
}
