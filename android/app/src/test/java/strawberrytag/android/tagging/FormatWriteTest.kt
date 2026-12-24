package strawberrytag.android.tagging

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

/** Alle Felder in allen Formaten, die der Tag-Editor schreibt: ändern, wieder lesen, löschen. */
class FormatWriteTest {
    @get:Rule
    val folder = TemporaryFolder()

    private val formats = listOf("mp3", "flac", "ogg", "oga", "opus", "m4a", "m4b", "mp4", "wav", "aiff", "aif", "wma", "dsf")
    private val sources = mapOf("oga" to "ogg", "m4b" to "m4a", "mp4" to "m4a", "aif" to "aiff")

    private fun audio(ext: String) = File(folder.root, "tone.$ext").apply {
        writeBytes(this@FormatWriteTest.javaClass.getResourceAsStream("/audio/tone.${sources[ext] ?: ext}")!!.use { it.readBytes() })
    }

    private val values = mapOf(
        "title" to "Größe ♥", "artist" to "Jemand", "album" to "Älbum", "albumartist" to "Alle", "track" to "3", "disc" to "2",
        "year" to "2023", "genre" to "Hörspiel", "composer" to "Bach", "performer" to "Chor", "grouping" to "Gruppe",
        "comment" to "Kommentar", "lyrics" to "Zeile 1\nZeile 2",
    )
    private val libraryFields = listOf("title", "artist", "album", "albumartist", "track", "disc", "year", "genre", "composer")

    private fun library(file: File): Map<String, String> {
        val tags = file.inputStream().use { TagReader.read(it.channel, file.extension == "mp3") }!!
        return libraryFields.associateWith { f ->
            when (f) {
                "track", "disc" -> TagReader.number(tags[f]).toString()
                "year" -> TagReader.year(tags[f]).toString()
                else -> tags[f].orEmpty()
            }
        }
    }

    @Test fun editorReadsWhatItWrote() {
        val errors = ArrayList<String>()
        for (ext in formats) runCatching {
            val file = audio(ext)
            TagIO.writeFile(file, values, CoverChange.Keep)
            val read = TagIO.readFile(file).values
            for ((f, v) in values) if (read[f] != v) errors += "$ext $f: ${read[f]}"
            TagIO.writeFile(file, mapOf("composer" to "", "genre" to "Rock"), CoverChange.Keep)
            val again = TagIO.readFile(file).values
            if (again["composer"] != "" || again["genre"] != "Rock" || again["title"] != values["title"]) errors += "$ext nach dem Löschen: $again"
        }.onFailure { errors += "$ext: $it" }
        assertEquals("", errors.joinToString("\n"))
    }

    @Test fun libraryShowsWhatWasWritten() {
        val errors = ArrayList<String>()
        for (ext in formats) runCatching {
            val file = audio(ext)
            TagIO.writeFile(file, values, CoverChange.Keep)
            val read = library(file)
            for (f in libraryFields) if (read[f] != values[f]) errors += "$ext $f: ${read[f]}"
        }.onFailure { errors += "$ext: $it" }
        assertEquals("", errors.joinToString("\n"))
    }

    @Test fun coverIsKeptAndRemoved() {
        val still = javaClass.getResourceAsStream("/covers/still.jpg")!!.use { it.readBytes() }
        val errors = ArrayList<String>()
        for (ext in formats) runCatching {
            val file = audio(ext)
            TagIO.writeFile(file, emptyMap(), CoverChange.Set(still, "image/jpeg"))
            TagIO.writeFile(file, mapOf("title" to "x"), CoverChange.Keep)
            if (TagIO.readFile(file).cover?.contentEquals(still) != true) errors += "$ext: Cover fehlt"
            TagIO.writeFile(file, emptyMap(), CoverChange.Remove)
            if (TagIO.readFile(file).cover != null) errors += "$ext: Cover bleibt"
        }.onFailure { errors += "$ext: $it" }
        assertEquals("", errors.joinToString("\n"))
    }

    @Test fun wavKeepsItsOldTags() {
        val file = audio("wav")
        TagIO.writeFile(file, mapOf("artist" to "Neu"), CoverChange.Keep)
        assertEquals("Ton", TagIO.readFile(file).values["title"])
        assertEquals("Neu", library(file)["artist"])
        TagIO.writeFile(file, mapOf("title" to ""), CoverChange.Keep)
        assertEquals("", TagIO.readFile(file).values["title"])
        assertEquals("", library(file)["title"])
    }

    @Test fun readsOldTagsOfWaveFiles() {
        assertEquals("Ton", audio("wav").inputStream().use { TagReader.read(it.channel, false) }!!["title"])
        assertNull(audio("dsf").inputStream().use { TagReader.read(it.channel, false) }!!["title"])
    }
}
