package strawberrytag.android.tagging

import java.io.File
import org.jaudiotagger.audio.AudioFileIO
import org.jaudiotagger.tag.FieldKey
import org.junit.Assert.assertEquals
import org.junit.Assert.assertThrows
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import strawberrytag.android.TextException
import strawberrytag.android.sync.TagSyncFields

/** Was der Abgleich der Tags in echten Dateien sieht. */
class SyncValuesTest {
    @get:Rule
    val folder = TemporaryFolder()

    private val formats = listOf("mp3", "flac", "ogg", "opus", "m4a", "wav", "aiff", "wma", "dsf")

    private fun audio(ext: String) = File(folder.root, "tone.$ext").apply {
        writeBytes(this@SyncValuesTest.javaClass.getResourceAsStream("/audio/tone.$ext")!!.use { it.readBytes() })
    }

    private val values = mapOf(
        "title" to "Größe ♥", "artist" to "Jemand", "album" to "Älbum", "albumartist" to "Alle", "track" to "3", "disc" to "2",
        "year" to "2023", "genre" to "Rock", "composer" to "Bach", "grouping" to "Gruppe", "comment" to "Kommentar", "lyrics" to "Zeile 1\nZeile 2",
    )
    private val edited = mapOf(
        "title" to "x", "artist" to "x", "album" to "x", "albumartist" to "x", "track" to "4", "disc" to "1", "year" to "1999", "genre" to "Pop",
        "composer" to "x", "grouping" to "x", "comment" to "x", "lyrics" to "x",
    )

    private fun read(file: File) = TagSyncFields.of(TagIO.readValues(file), null)

    @Test fun everyFieldInEveryFormat() {
        val errors = ArrayList<String>()
        for (ext in formats) runCatching {
            val file = audio(ext)
            TagIO.writeFile(file, values, CoverChange.Keep)
            val first = read(file)
            for ((field, value) in edited) {
                val before = read(file)
                TagIO.writeFile(file, mapOf(field to value), CoverChange.Keep)
                val after = read(file)
                // Alle Felder, damit auffällt, wenn eines ein anderes mit ändert.
                val changes = TagSyncFields.changes(before, after, values.keys)
                val name = if (field == "track" || field == "disc") "position" else field
                val old = if (field == "track") listOf("3", "2") else if (field == "disc") listOf("4", "2") else listOf(values.getValue(field))
                val new = if (field == "track") listOf("4", "2") else if (field == "disc") listOf("4", "1") else listOf(value)
                if (changes != mapOf(name to (old to new))) errors += "$ext $field: $changes"
            }
            TagIO.writeFile(file, values, CoverChange.Keep)
            if (read(file) != first) errors += "$ext zurück: ${read(file)} statt $first"
            TagIO.writeFile(file, mapOf("composer" to ""), CoverChange.Keep)
            if (read(file)["composer"] != emptyList<String>()) errors += "$ext gelöscht: ${read(file)["composer"]}"
        }.onFailure { errors += "$ext: $it" }
        assertEquals("", errors.joinToString("\n"))
    }

    @Test fun writesAllValues() {
        val errors = ArrayList<String>()
        for (ext in listOf("mp3", "flac", "ogg", "opus", "m4a")) runCatching {
            val file = audio(ext)
            TagIO.writeFile(file, values, CoverChange.Keep)
            val before = read(file)
            val artists = listOf("Erste", "Zweite", "Dritte")
            TagIO.writeFile(file, emptyMap(), CoverChange.Keep, mapOf("artist" to artists))
            if (read(file) != before + ("artist" to artists)) errors += "$ext: ${read(file)}"
            TagCheck(before, mapOf("artist" to artists)).after(read(file))
            // Wieder einer, und ein Feld ohne Wert.
            TagIO.writeFile(file, emptyMap(), CoverChange.Keep, mapOf("artist" to listOf("Jemand"), "comment" to emptyList<String>()))
            if (read(file) != before + ("comment" to emptyList<String>())) errors += "$ext zurück: ${read(file)}"
        }.onFailure { errors += "$ext: $it" }
        assertEquals("", errors.joinToString("\n"))
    }

    @Test fun checksBeforeAndAfter() {
        val check = TagCheck(mapOf("title" to listOf("a"), "filename" to listOf("x")), mapOf("title" to listOf("b"), "filename" to listOf("y")))
        check.before(mapOf("title" to listOf("a")))
        check.after(mapOf("title" to listOf("b")))
        check.name("y")
        assertThrows(TextException::class.java) { check.before(mapOf("title" to listOf("b"))) }
        assertThrows(TextException::class.java) { check.after(mapOf("title" to emptyList<String>())) }
        assertThrows(TextException::class.java) { check.name("y (1)") }
    }

    @Test fun allValues() {
        val errors = ArrayList<String>()
        for (ext in listOf("mp3", "flac", "ogg", "m4a")) {
            val file = audio(ext)
            val audio = AudioFileIO.read(file)
            audio.tagOrCreateAndSetDefault.apply {
                setField(FieldKey.ARTIST, "Erste")
                addField(FieldKey.ARTIST, "Zweite")
            }
            audio.commit()
            val artists = read(file)["artist"]
            if (artists != listOf("Erste", "Zweite")) errors += "$ext: $artists"
        }
        assertEquals("", errors.joinToString("\n"))
    }
}
