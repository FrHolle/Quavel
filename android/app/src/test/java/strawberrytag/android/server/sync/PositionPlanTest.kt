package strawberrytag.android.server.sync

import org.json.JSONArray
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.resume.ResumeRecord
import strawberrytag.android.resume.WorkInput
import strawberrytag.android.resume.WorkResolver
import strawberrytag.android.server.ServerBookmark
import strawberrytag.android.server.ServerTrack
import strawberrytag.android.server.SubsonicClient

class PositionPlanTest {
    private val now = 1_798_900_000_000L
    private val resolver = WorkResolver()

    private fun track(id: String, number: Int, album: String = "Der Process", genre: String = "Hörbuch") =
        ServerTrack(id, "Kapitel $number", "Kafka", album, "al", "Kafka", genre, number, 1, 2020, 600_000, "", "mp3", "audio/mpeg", 128)

    private fun info(t: ServerTrack) = resolver.resolve(WorkInput(t.title, t.album, t.albumArtist, t.artist, t.genre, t.track, t.disc, t.durationMs, "x.mp3", ""))

    private fun record(t: ServerTrack, pos: Long, ms: Long, state: String = ResumeRecord.STATE_IN_PROGRESS) = info(t)!!.let {
        ResumeRecord(it.work, it.kind, it.track, pos, t.durationMs, 1.5, state, t = "%013d-0003-%s".format(ms, "a".repeat(32)))
    }

    private fun own(t: ServerTrack, pos: Long, heard: Long, saved: Long = heard) = ServerBookmark(t, pos, saved, BookmarkComment.of(heard, pos))

    private val known = HashMap<String, String>()

    private fun plan(marks: List<ServerBookmark>, records: List<ResumeRecord>, sent: Map<String, Long> = emptyMap()) =
        PositionPlan.of(marks, records, sent, now, ::info) { known[it.track] }

    private val one = track("1", 1)
    private val two = track("2", 2)

    @Test fun theLaterListeningTimeCountsNotTheLaterUpload() {
        // Anderswo um 1000 gehört, aber erst um 9000 gesendet; hier um 5000 gehört.
        val late = own(one, 60_000, now - 9_000, saved = now - 1_000)
        val p = plan(listOf(late), listOf(record(one, 120_000, now - 5_000)))
        assertTrue(p.take.isEmpty())
        assertEquals(120_000L, p.put.single().record.posMs)
        // Ein fremdes Programm schreibt keinen Kommentar: Dann gilt die Zeit des Servers.
        val foreign = ServerBookmark(one, 300_000, now - 1_000, "")
        assertEquals(300_000L, plan(listOf(foreign), listOf(record(one, 120_000, now - 5_000))).take.single().posMs)
        // Die Stelle passt nicht mehr zum Kommentar: von einem anderen Programm verschoben.
        assertEquals(now - 1_000, BookmarkComment.heardMs(late.copy(positionMs = 1)))
    }

    @Test fun aTakenPositionIsNotSentBack() {
        val mark = own(two, 90_000, now - 1_000)
        val taken = plan(listOf(mark), listOf(record(one, 10_000, now - 5_000))).take.single()
        assertEquals(1.5, taken.speed, 0.0)
        assertTrue(plan(listOf(mark), listOf(taken)).isEmpty)
        // Auch ohne örtlichen Eintrag, und danach ist Ruhe.
        val fresh = plan(listOf(mark), emptyList()).take.single()
        assertTrue(plan(listOf(mark), listOf(fresh)).isEmpty)
    }

    @Test fun aNewChapterReplacesTheOwnBookmarkOnly() {
        known[info(two)!!.track] = "2"
        val foreign = ServerBookmark(track("3", 3), 5_000, now - 9_000, "Handy")
        val p = plan(listOf(own(one, 10_000, now - 8_000), foreign), listOf(record(two, 20_000, now - 1_000)))
        assertEquals("2", p.put.single().trackId)
        assertEquals(listOf("1"), p.delete)
    }

    @Test fun finishedWorksLoseTheOwnBookmark() {
        val foreign = ServerBookmark(two, 5_000, now - 9_000, "")
        val p = plan(listOf(own(one, 10_000, now - 8_000), foreign), listOf(record(one, 0, now - 1_000, ResumeRecord.STATE_FINISHED)))
        assertEquals(listOf("1"), p.delete)
        assertTrue(p.take.isEmpty() && p.put.isEmpty())
        // Danach anderswo wieder begonnen.
        val again = plan(listOf(own(one, 10_000, now)), listOf(record(one, 0, now - 1_000, ResumeRecord.STATE_FINISHED)))
        assertTrue(again.take.single().isInProgress)
    }

    @Test fun aRemovedBookmarkIsNotCreatedAgain() {
        known[info(one)!!.track] = "1"
        val r = record(one, 10_000, now - 5_000)
        assertEquals(1, plan(emptyList(), listOf(r)).put.size)
        assertTrue(plan(emptyList(), listOf(r), sent = mapOf(r.work to now - 5_000)).isEmpty)
        assertEquals("erst nach neuem Hören", 1, plan(emptyList(), listOf(r), sent = mapOf(r.work to now - 6_000)).put.size)
    }

    @Test fun musicUnknownTitlesAndOldBookmarksAreLeftAlone() {
        val music = own(track("m", 1, "Abbey Road", "Rock"), 10_000, now)
        val old = own(one, 10_000, now - 400L * ResumeRecord.DAY_MS)
        assertTrue(plan(listOf(music, old), emptyList()).isEmpty)
        assertTrue("nie vom Server gehört", plan(emptyList(), listOf(record(two, 1_000, now))).isEmpty)
        // Eine falsch gehende Serveruhr soll nicht auf Dauer gewinnen.
        assertEquals(now, ResumeRecord.clockMs(plan(listOf(ServerBookmark(one, 5_000, now + 1_000_000, "")), emptyList()).take.single().t))
    }

    @Test fun parsesBookmarks() {
        val list = SubsonicClient.parseBookmarks(
            JSONArray("""[{"position":1234,"username":"anna","comment":"c","created":"2023-03-13T16:30:35Z","changed":"2023-03-14T16:30:35.5+01:00","entry":{"id":"7","title":"K","userRating":4,"playCount":3,"played":"2023-03-14T16:30:35"}},{"position":5}]"""),
        )
        assertEquals(1, list.size)
        assertEquals(1_678_807_835_500L, list[0].changedMs)
        assertEquals(Triple(4, 3, 1_678_811_435_000L), list[0].track.let { Triple(it.userRating, it.playCount, it.playedMs) })
        assertEquals(0L, SubsonicClient.parseTime("gestern"))
    }

    @Test fun stateSurvivesARestart() {
        var file: String? = null
        val state = ServerSyncState(null) { file = it }
        state.setActive(ServerContent.Positions, true)
        state.rememberTrack(listOf("meta:a", ""), "7")
        state.setSent(mapOf("album:a" to 5L))
        state.setRating("7", 3)
        state.setRating("7", 4)
        state.ratingSent("7", 3)
        val again = ServerSyncState(file) {}
        assertEquals("nach dem Senden geändert, bleibt offen", mapOf("7" to 4), again.ratings())
        assertEquals(setOf(ServerContent.Positions), again.active())
        assertEquals("7", again.trackId("meta:a"))
        assertNull(again.trackId(""))
        assertEquals(mapOf("album:a" to 5L), again.sent())
        assertTrue(ServerSyncState("kaputt") {}.active().isEmpty())
    }

    @Test fun aWrongClockOfTheServerDoesNotWinAgain() {
        val mark = ServerBookmark(one, 60_000, now + 3_600_000, "")
        assertEquals(60_000L, plan(listOf(mark), emptyList()).take.single().posMs)
        // Einmal übernommen und danach hier weitergehört.
        val p = plan(listOf(mark), listOf(record(one, 120_000, now - 1_000)), mapOf(info(one)!!.work to now - 5_000))
        assertTrue(p.take.isEmpty())
        assertEquals(120_000L, p.put.single().record.posMs)
    }
}
