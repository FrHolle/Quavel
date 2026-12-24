package strawberrytag.android.resume

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** Gleiche Fälle wie `SpokenWorks…` in `tests/src/resume_test.cpp`. */
class SpokenWorkTest {
    private val day = ResumeRecord.DAY_MS
    private val now = 1_800_000_000_000L

    private fun song(album: String, genre: String, track: Int, minutes: Int = 10, file: String = "$track.mp3") =
        WorkInput("Titel $track", album, "A", "", genre, track, 1, minutes * 60_000L, file, "Musik/$album")

    private fun works(songs: List<WorkInput>) = SpokenWork.fromSongs(songs, WorkResolver(library = songs)) { it }

    private fun record(work: SpokenWork<WorkInput>, index: Int, posMs: Long, ageDays: Int = 0) = ResumeRecord(
        work.info.work, work.info.kind, WorkKey.songKey(work.inputs[index]), posMs, t = "${now - ageDays * day}-0000-a",
    )

    @After fun reset() { ResumeRecord.expiryDaysByKind = emptyMap() }

    @Test fun listsWorksWithTheirSongsInOrder() {
        val list = works(
            listOf(
                song("Buch 10", "Hörbuch", 1), song("Buch 2", "Hörbuch", 3), song("Buch 2", "Hörbuch", 1), song("Buch 2", "Rock", 2, 5),
                song("Platte", "Rock", 1),
            ),
        )
        assertEquals(listOf("Buch 2", "Buch 10"), list.map { it.title })
        assertEquals(listOf(1, 2, 3), list[0].songs.map { it.track })
        assertEquals(25 * 60_000L, list[0].lengthMs)
    }

    @Test fun progressOfTheWholeWork() {
        val work = works((1..3).map { song("Buch", "Hörbuch", it) }).single()
        val status = work.status(listOf(record(work, 1, 120_000)), now)
        assertEquals(1, status.current)
        assertEquals(12 * 60_000L, status.positionMs)
        assertEquals(117_000L, status.resumeMs(now))
        // Fehlt das Kapitel, steht das Werk nicht in „Weiterhören“.
        assertEquals(-1, work.status(listOf(record(work, 1, 0).copy(track = "meta:weg")), now).current)
        val finished = work.status(listOf(record(work, 2, 0).copy(state = ResumeRecord.STATE_FINISHED)), now)
        assertTrue(finished.finished)
        assertFalse(finished.inProgress)
    }

    @Test fun findsTheChapterWhenOnlyItsTitleChanged() {
        val work = works((1..3).map { song("Buch", "Hörbuch", it) }).single()
        val old = WorkKey.songKey(work.inputs[1].copy(title = "KÃ¤se | â€œ2"))
        assertEquals(1, work.indexOf(record(work, 0, 0).copy(track = old)))
        assertEquals(-1, work.indexOf(record(work, 0, 0).copy(track = WorkKey.songKey(work.inputs[1].copy(title = "x", durationMs = 1000)))))
        assertEquals(-1, work.indexOf(record(work, 0, 0).copy(track = WorkKey.songKey(work.inputs[1].copy(title = "x", album = "Anderes")))))
    }

    @Test fun periodsCanBeChanged() {
        val work = works(listOf(song("Buch", "Hörbuch", 1))).single()
        assertFalse(work.status(listOf(record(work, 0, 60_000, 300)), now).expiresSoon(now))
        assertTrue(work.status(listOf(record(work, 0, 60_000, 355)), now).expiresSoon(now))
        assertFalse(work.status(listOf(record(work, 0, 60_000, 400)), now).inProgress)
        ResumeRecord.expiryDaysByKind = mapOf(ResumeRecord.KIND_AUDIOBOOK to 0)
        val never = work.status(listOf(record(work, 0, 60_000, 4000)), now)
        assertTrue(never.inProgress)
        assertFalse(never.expiresSoon(now))
        assertFalse(record(work, 0, 0, 4000).isDroppable(now, 30))
    }
}
