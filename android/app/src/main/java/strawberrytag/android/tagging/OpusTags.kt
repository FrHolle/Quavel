package strawberrytag.android.tagging

import org.jaudiotagger.audio.flac.metadatablock.MetadataBlockDataPicture
import strawberrytag.android.data.ImageData
import java.io.BufferedInputStream
import java.io.BufferedOutputStream
import java.io.ByteArrayOutputStream
import java.io.EOFException
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.io.OutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.Base64

/**
 * Liest und schreibt die Tags von Opus-Dateien (RFC 7845), die jaudiotagger nicht kennt.
 *
 * Neu geschrieben wird nur das Paket mit den Tags. Die Tonseiten behalten ihren Inhalt und bekommen höchstens eine neue
 * Seitennummer samt Prüfsumme. Nicht geänderte Felder bleiben Byte für Byte und in ihrer Reihenfolge erhalten.
 */
object OpusTags {
    private const val MAGIC = "OpusTags"
    private const val PICTURE = "METADATA_BLOCK_PICTURE"
    private const val MAX_TAGS = 64 shl 20
    private const val FRONT_COVER = 3
    private const val CONTINUED = 1
    private const val LAST = 4

    /** Namen je Feld: Der erste wird geschrieben, alle werden ersetzt. Dieselben wie am Desktop. */
    private val names = mapOf(
        "title" to listOf("TITLE"), "artist" to listOf("ARTIST"), "album" to listOf("ALBUM"),
        "albumartist" to listOf("ALBUMARTIST", "ALBUM ARTIST"), "track" to listOf("TRACKNUMBER", "TRACKNUM"), "disc" to listOf("DISCNUMBER"),
        "year" to listOf("DATE", "YEAR"), "genre" to listOf("GENRE"), "composer" to listOf("COMPOSER"), "performer" to listOf("PERFORMER"),
        "grouping" to listOf("GROUPING", "CONTENT GROUP"), "comment" to listOf("COMMENT", "DESCRIPTION"),
        "lyrics" to listOf("LYRICS", "UNSYNCEDLYRICS"),
    )
    private val coverNames = listOf(PICTURE, "COVERART", "COVERARTMIME")

    /** Ob es eine Opus-Datei ist; die Endung sagt es nicht sicher, `.ogg` kann auch Opus enthalten. */
    fun isOpus(file: File): Boolean = try {
        file.inputStream().use { Page.read(it) }?.body?.startsWith("OpusHead") == true
    } catch (_: IOException) {
        false
    }

    /** Alle Werte je Feld; bei mehreren Namen zählt der erste vorhandene. */
    fun values(file: File): Map<String, List<String>> {
        val entries = file.inputStream().buffered().use { Header.read(it) }.comments.entries
        return names.mapValues { (_, names) ->
            names.firstNotNullOfOrNull { name -> entries.filter { it.name == name }.map { it.value }.filter { it.isNotBlank() }.ifEmpty { null } }.orEmpty()
        }
    }

    /** Das eingebettete Bild und sein Typ, bevorzugt die Vorderseite. */
    fun cover(file: File): Pair<ByteArray, String>? {
        val pictures = file.inputStream().buffered().use { Header.read(it) }.comments.entries.filter { it.name == PICTURE }.mapNotNull {
            runCatching { MetadataBlockDataPicture(ByteBuffer.wrap(Base64.getMimeDecoder().decode(it.value))) }.getOrNull()
        }
        val picture = pictures.firstOrNull { it.pictureType == FRONT_COVER } ?: pictures.firstOrNull() ?: return null
        return picture.imageData to picture.mimeType
    }

    /** Ändert die Datei. Bei einem Fehler bleibt sie, wie sie war. */
    fun write(file: File, changes: Map<String, String>, cover: CoverChange, lists: Map<String, List<String>> = emptyMap()) {
        val temp = File(file.path + ".new")
        try {
            BufferedInputStream(file.inputStream(), BUFFER).use { input ->
                val header = Header.read(input)
                for ((field, value) in changes) header.comments.set(names.getValue(field), listOf(value.trim()))
                for ((field, values) in lists) header.comments.set(names.getValue(field), values)
                when (cover) {
                    CoverChange.Keep -> Unit
                    CoverChange.Remove -> header.comments.set(coverNames, emptyList())
                    is CoverChange.Set -> header.comments.set(coverNames, listOf(encode(cover)))
                }
                BufferedOutputStream(temp.outputStream(), BUFFER).use { out ->
                    header.first.write(out)
                    val pages = pages(header.comments.toPacket(), header.first)
                    pages.forEach { it.write(out) }
                    copyAudio(input, out, header.first.serial, pages.size - header.tagPages)
                }
            }
            if (!temp.renameTo(file)) throw IOException("rename")
        } finally {
            temp.delete()
        }
    }

    private fun encode(cover: CoverChange.Set): String {
        val (width, height) = runCatching { ImageData.bounds(cover.data) }.getOrNull() ?: (0 to 0)
        val picture = MetadataBlockDataPicture(cover.data, FRONT_COVER, cover.mime, "", width, height, 0, 0)
        return Base64.getEncoder().encodeToString(picture.rawContent)
    }

    private fun pages(packet: ByteArray, first: Page): List<Page> {
        // Ein Paket endet mit einem Segment unter 255 Byte, notfalls einem leeren.
        val lacing = ByteArray(packet.size / 255 + 1) { i -> minOf(255, packet.size - i * 255).toByte() }
        val count = (lacing.size + 254) / 255
        return List(count) { i ->
            val head = first.head.copyOf()
            head[5] = (if (i > 0) CONTINUED else 0).toByte()
            // Ohne abgeschlossenes Paket hat eine Seite keine Zeitangabe (-1).
            val table = lacing.copyOfRange(i * 255, minOf(lacing.size, (i + 1) * 255))
            val from = i * 255 * 255
            Page(head, table, packet.copyOfRange(from, from + table.sumOf { it.toInt() and 0xFF })).apply {
                granule = if (i == count - 1) 0 else -1
                sequence = first.sequence + 1 + i
            }
        }
    }

    /** Kopiert den Rest; nur die Seiten dieses Datenstroms werden bis zu ihrem Ende neu nummeriert. */
    private fun copyAudio(input: InputStream, out: OutputStream, serial: Int, shift: Int) {
        while (shift != 0) {
            input.mark(Page.MAX_SIZE)
            val page = try { Page.read(input) } catch (_: IOException) {
                // Abgeschnittenes oder fremdes Ende: unverändert übernehmen.
                input.reset()
                break
            } ?: return
            if (page.serial == serial) page.sequence += shift
            // Fremde Seiten samt ihrer Prüfsumme unverändert lassen.
            page.write(out, newChecksum = page.serial == serial)
            if (page.serial == serial && page.flags and LAST != 0) break
        }
        input.copyTo(out)
    }

    private class Entry(val raw: ByteArray) {
        private val split = raw.indexOf('='.code.toByte())
        val name = if (split < 0) "" else String(raw, 0, split, Charsets.ISO_8859_1).uppercase()
        val value get() = String(raw, split + 1, raw.size - split - 1, Charsets.UTF_8)
    }

    private class Comments(val vendor: ByteArray, val entries: MutableList<Entry>, val rest: ByteArray) {
        /** Ersetzt alle Einträge mit diesen Namen an der Stelle des ersten; ohne Werte verschwinden sie. */
        fun set(names: List<String>, values: List<String>) {
            val at = entries.indexOfFirst { it.name in names }.takeIf { it >= 0 } ?: entries.size
            entries.removeAll { it.name in names }
            entries.addAll(at, values.filter { it.isNotEmpty() }.map { Entry("${names.first()}=$it".toByteArray()) })
        }

        fun toPacket(): ByteArray = ByteArrayOutputStream().apply {
            write(MAGIC.toByteArray())
            write(le32(vendor.size)); write(vendor)
            write(le32(entries.size))
            for (e in entries) { write(le32(e.raw.size)); write(e.raw) }
            write(rest)
        }.toByteArray()

        companion object {
            private fun le32(n: Int) = ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN).putInt(n).array()

            fun parse(packet: ByteArray): Comments {
                if (!packet.startsWith(MAGIC)) throw IOException("OpusTags")
                val b = ByteBuffer.wrap(packet, 8, packet.size - 8).order(ByteOrder.LITTLE_ENDIAN)
                fun size() = if (b.remaining() < 4) throw EOFException() else b.int
                fun block(): ByteArray {
                    val size = size()
                    if (size < 0 || size > b.remaining()) throw EOFException()
                    return ByteArray(size).also { b.get(it) }
                }
                val vendor = block()
                val count = size()
                if (count < 0 || count > b.remaining() / 4) throw EOFException()
                val entries = MutableList(count) { Entry(block()) }
                return Comments(vendor, entries, ByteArray(b.remaining()).also { b.get(it) })
            }
        }
    }

    /** Die Kopfseite und die Tags; danach steht der Strom am Anfang der Tonseiten. */
    private class Header(val first: Page, val comments: Comments, val tagPages: Int) {
        companion object {
            fun read(input: InputStream): Header {
                val first = Page.read(input) ?: throw EOFException()
                if (!first.body.startsWith("OpusHead")) throw IOException("OpusHead")
                val packet = ByteArrayOutputStream()
                var pages = 0
                while (true) {
                    val page = Page.read(input) ?: throw EOFException()
                    // Mehrere Ströme nebeneinander (etwa Video) werden nicht bearbeitet.
                    if (page.serial != first.serial) throw IOException("Ogg")
                    pages++
                    packet.write(page.body)
                    if (packet.size() > MAX_TAGS) throw IOException("OpusTags")
                    val end = page.lacing.indexOfFirst { it.toInt() != -1 }
                    if (end < 0) continue
                    // Der Ton muss auf einer neuen Seite beginnen.
                    if (end != page.lacing.size - 1) throw IOException("OpusTags")
                    return Header(first, Comments.parse(packet.toByteArray()), pages)
                }
            }
        }
    }

    private class Page(val head: ByteArray, val lacing: ByteArray, val body: ByteArray) {
        private val fields = ByteBuffer.wrap(head).order(ByteOrder.LITTLE_ENDIAN)
        val flags get() = head[5].toInt()
        var granule: Long
            get() = fields.getLong(6)
            set(v) { fields.putLong(6, v) }
        val serial get() = fields.getInt(14)
        var sequence: Int
            get() = fields.getInt(18)
            set(v) { fields.putInt(18, v) }

        fun write(out: OutputStream, newChecksum: Boolean = true) {
            head[26] = lacing.size.toByte()
            if (newChecksum) {
                fields.putInt(22, 0)
                fields.putInt(22, checksum(body, checksum(lacing, checksum(head, 0))))
            }
            out.write(head); out.write(lacing); out.write(body)
        }

        companion object {
            const val MAX_SIZE = 27 + 255 + 255 * 255

            /** Die nächste Seite, null am Dateiende. */
            fun read(input: InputStream): Page? {
                val head = ByteArray(27)
                val n = fill(input, head)
                if (n == 0) return null
                if (n < head.size) throw EOFException()
                if (!head.startsWith("OggS")) throw IOException("OggS")
                val lacing = ByteArray(head[26].toInt() and 0xFF)
                if (fill(input, lacing) < lacing.size) throw EOFException()
                val body = ByteArray(lacing.sumOf { it.toInt() and 0xFF })
                if (fill(input, body) < body.size) throw EOFException()
                return Page(head, lacing, body)
            }

            private fun fill(input: InputStream, target: ByteArray): Int {
                var n = 0
                while (n < target.size) {
                    val read = input.read(target, n, target.size - n)
                    if (read < 0) break
                    n += read
                }
                return n
            }
        }
    }

    /** CRC-32 wie in Ogg: Polynom 04C11DB7, ohne Spiegelung. */
    private val crcTable = IntArray(256) { i ->
        var r = i shl 24
        repeat(8) { r = if (r < 0) (r shl 1) xor 0x04C11DB7 else r shl 1 }
        r
    }

    private fun checksum(data: ByteArray, start: Int): Int {
        var crc = start
        for (b in data) crc = (crc shl 8) xor crcTable[(crc ushr 24) xor (b.toInt() and 0xFF)]
        return crc
    }

    private fun ByteArray.startsWith(text: String) = size >= text.length && text.indices.all { this[it].toInt() == text[it].code }

    private const val BUFFER = 256 * 1024
}
