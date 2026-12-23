package strawberrytag.android.resume

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class MissingWorkTest {
    private val now = 1_800_000_000_000L

    private fun record(work: String, track: String = "", age: Long = 0, workAlt: String = "", trackAlt: String = "", state: String = ResumeRecord.STATE_IN_PROGRESS) =
        ResumeRecord(work, ResumeRecord.KIND_AUDIOBOOK, track, 44_000, state = state, t = "${now - age}-0000-b", workAlt = workAlt, trackAlt = trackAlt)

    private fun missing(vararg records: ResumeRecord, songs: List<WorkInput> = emptyList()) = MissingWork.fromRecords(
        records.toList(), SpokenWork.fromSongs(songs, WorkResolver(library = songs)) { it }.map { it.info }, MissingWork.keysOf(songs), now,
    )

    @Test fun namesComeFromTheKeys() {
        val list = missing(
            record("album:michael ende|die unendliche geschichte", "meta:michael ende|die unendliche geschichte|1|14|kapitel 14|128"),
            record("album:a|zwei cds", "meta:a|zwei cds|2|3|x|10", age = 1),
            record("dir:/musik/Mein Buch", age = 2),
            record("meta:sender|die sendung|0|7|folge 7 | teil 1|600", "meta:sender|die sendung|0|7|folge 7 | teil 1|600", age = 3),
            record("mbalbum:1", "mb:2", age = 4, workAlt = "album:b|buch", trackAlt = "meta:b|buch|1|5|e|10"),
            record("mbalbum:9", "mb:9", age = 5),
        )
        assertEquals(listOf("die unendliche geschichte", "zwei cds", "Mein Buch", "folge 7 | teil 1", "buch"), list.map { it.title })
        assertEquals(listOf("michael ende", "a", "", "sender", "b"), list.map { it.artist })
        assertEquals(listOf(14, 0, 0, 0, 5), list.map { it.chapter })
        assertEquals("die sendung", list[3].album)
    }

    @Test fun onlyOpenWorksWithoutFiles() {
        val book = WorkInput("T", "Buch", "A", "", "Hörbuch", 1, 1, 60_000, "1.mp3", "Musik/Buch")
        val music = book.copy(album = "Platte", genre = "Rock")
        val loose = book.copy(album = "", folder = "", genre = "Rock")
        val list = missing(
            record("album:a|buch"),
            // Hier als Musik behandelt, die Dateien sind aber da.
            record("album:a|platte"),
            record("mbalbum:1", workAlt = "album:a|buch"),
            record("album:a|fertig", state = ResumeRecord.STATE_FINISHED),
            record("album:a|alt", age = 400 * ResumeRecord.DAY_MS),
            record("album:a|fehlt"),
            songs = listOf(book, music, loose),
        )
        assertEquals(listOf("fehlt"), list.map { it.title })
        assertTrue(missing().isEmpty())
    }
}
