package strawberrytag.android.tagging

import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.R
import strawberrytag.android.UiText

class TrackMatcherTest {
    private val release = MbRelease("rel1", "Album", "Band", "2001-05-02", "DE", "CD", 4, "")
    private val detail = MbReleaseDetail(
        release,
        listOf(
            MbTrack(1, 1, "Intro", "Band", 60_000, "rec1"),
            MbTrack(1, 2, "Second Song", "Band", 200_000, "rec2"),
            MbTrack(1, 3, "Third Song (Live)", "Band", 245_000, "rec3"),
            MbTrack(1, 4, "Finale", "Band", 300_000, "rec4"),
        ),
        1,
    )

    private fun match(rec: String, pos: Int) = RecordingMatch(rec, "", "", 0, "rel1", "Album", "Band", "", "", 1, 1, pos, 4, 0.95)

    @Test fun singleSongWithoutTrackNumberIsNotTrackOne() {
        // Früher: ohne Titelnummer nach Reihenfolge → immer Titel 1.
        val plan = TrackMatcher.assign(listOf(TrackMatcher.FileInfo("third song", null, null, 246_000)), detail)
        assertEquals(3, plan[0]?.position)
    }

    @Test fun fingerprintBeatsWrongTrackNumber() {
        val f = TrackMatcher.FileInfo("Intro", 1, 1, 61_000, listOf(match("rec4", 4)))
        assertEquals(4, TrackMatcher.assign(listOf(f), detail)[0]?.position)
    }

    @Test fun shuffledFilesGetTheirOwnTracks() {
        val files = listOf(
            TrackMatcher.FileInfo("", null, null, 300_500, fileName = "04 Finale"),
            TrackMatcher.FileInfo("", null, null, 60_400, fileName = "01 - Intro"),
            TrackMatcher.FileInfo("Second Song", null, null, 199_000),
        )
        val plan = TrackMatcher.assign(files, detail)
        assertEquals(listOf(4, 1, 2), (0..2).map { plan[it]?.position })
    }

    @Test fun unrelatedFileStaysUnassigned() {
        assertNull(TrackMatcher.assign(listOf(TrackMatcher.FileInfo("Something Else", 7, null, 30_000)), detail)[0])
    }

    @Test fun releaseCandidatesPreferCoverage() {
        val other = match("recX", 1).copy(releaseId = "rel2", score = 0.99)
        val c = TrackMatcher.releaseCandidates(listOf(listOf(match("rec1", 1), other), listOf(match("rec2", 2))))
        assertEquals("rel1", c.first().match.releaseId)
        assertEquals(2, c.first().files)
    }

    @Test fun parsesAcoustIdLookup() {
        val json = JSONObject(
            """{"status":"ok","results":[{"id":"a","score":0.93,"recordings":[{"id":"rec3","title":"Third Song","duration":245.2,
               "artists":[{"name":"Band"}],"releases":[{"id":"rel1","title":"Album","medium_count":2,"track_count":20,
               "date":{"year":2001,"month":5},"country":"DE","mediums":[{"position":2,"track_count":10,
               "tracks":[{"position":3,"title":"Third Song (Live)","artists":[{"name":"Band","joinphrase":" feat. "},{"name":"Guest"}]}]}]}]}]}]}""",
        )
        val m = AcoustId.parse(json).single()
        assertEquals(listOf("rec3", "rel1", "2001-05", "Band feat. Guest"), listOf(m.recordingId, m.releaseId, m.date, m.artist))
        assertEquals(listOf(2, 2, 3, 10), listOf(m.disc, m.discCount, m.position, m.trackCount))
        assertEquals(245_200L, m.lengthMs)
    }

    @Test fun acoustIdErrorIsReported() {
        val e = runCatching { AcoustId.parse(JSONObject("""{"status":"error","error":{"code":4,"message":"invalid API key"}}""")) }.exceptionOrNull()
        assertEquals(UiText.Res(R.string.acoustid_invalid_key), (e as AcoustIdException).text)
    }

    @Test fun parsesMusicBrainzRecordingSearch() {
        val json = JSONObject(
            """{"recordings":[{"id":"rec3","score":100,"title":"Third Song","length":245000,"artist-credit":[{"name":"Band"}],
               "releases":[{"id":"rel1","title":"Album","date":"2001","country":"DE","track-count":12,
               "media":[{"position":1,"format":"CD","track-count":12,"track-offset":2,"track":[{"id":"t","number":"3","title":"Third Song","length":245000}]}]}]}]}""",
        )
        val m = MusicBrainz.parseRecordings(json).single()
        assertEquals(listOf(1, 3, 12), listOf(m.disc, m.position, m.trackCount))
        assertEquals("Band", m.releaseArtist)
        assertEquals(1.0, m.score, 0.0)
    }
}
