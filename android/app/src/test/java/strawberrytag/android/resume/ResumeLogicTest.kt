package strawberrytag.android.resume

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** Gleiche Fälle wie `tests/src/resume_test.cpp` am Desktop, damit Schlüssel und Regeln übereinstimmen. */
class ResumeLogicTest {
    private val day = ResumeRecord.DAY_MS
    private val now = 1_800_000_000_000L

    private fun clock(ms: Long, counter: Int = 0, device: String = "local") = "%013d-%04d-%s".format(java.util.Locale.ROOT, ms, counter, device)

    private fun chapter(genre: String, track: Int, fileName: String = "$track.mp3") = WorkInput(
        title = "Kapitel $track", album = "Das  Buch", albumArtist = "Erzählerin", artist = "", genre = genre,
        track = track, disc = 1, durationMs = 1801_000L, fileName = fileName, folder = "/musik/buch",
    )

    private fun record(work: String, kind: String, tMs: Long, state: String = ResumeRecord.STATE_IN_PROGRESS, pinned: Boolean = false) =
        ResumeRecord(work = work, kind = kind, track = "mb:1", posMs = 60_000, state = state, pinned = pinned, t = clock(tMs))

    @Test fun normalize() {
        assertEquals("die drei ???", WorkKey.normalizeKeyPart("  Die   DREI ??? "))
        assertEquals("finale", WorkKey.normalizeKeyPart("ﬁnale"))
    }

    @Test fun detectKind() {
        assertEquals("audiobook", WorkKey.detectKind(chapter("Hörbuch", 1)))
        assertEquals("audiobook", WorkKey.detectKind(chapter("Audiobook; Fantasy", 1)))
        assertEquals("drama", WorkKey.detectKind(chapter("Hörspiel", 1)))
        assertEquals("podcast", WorkKey.detectKind(chapter("Podcast", 1)))
        assertEquals("", WorkKey.detectKind(chapter("Rock", 1)))
        assertEquals("", WorkKey.detectKind(chapter("", 1)))
        assertEquals("audiobook", WorkKey.detectKind(chapter("", 1, fileName = "buch.M4B")))
        assertEquals("podcast", WorkKey.detectKind(chapter("", 1).copy(isPodcast = true)))
        assertEquals("audiobook", WorkKey.detectKind(chapter("", 1).copy(isAudiobook = true)))
    }

    @Test fun workKeys() {
        val one = chapter("Hörbuch", 1)
        val two = chapter("Hörbuch", 2)
        assertEquals("album:erzählerin|das buch", WorkKey.forSong(one, "audiobook"))
        assertEquals(WorkKey.forSong(one, "audiobook"), WorkKey.forSong(two, "audiobook"))
        assertNotEquals(WorkKey.songKey(one), WorkKey.songKey(two))
        // Genau derselbe Schlüssel wie am Desktop.
        assertEquals("meta:erzählerin|das buch|1|1|kapitel 1|1802", WorkKey.songKey(one))

        val withMbid = one.copy(musicbrainzAlbumId = "abc", musicbrainzTrackId = "t1")
        assertEquals("mbalbum:abc", WorkKey.forSong(withMbid, "audiobook"))
        assertEquals("mb:t1", WorkKey.songKey(withMbid))

        assertNotEquals(WorkKey.forSong(chapter("Podcast", 1), "podcast"), WorkKey.forSong(chapter("Podcast", 2), "podcast"))
        assertEquals("meta:erzählerin|das buch|0|1|kapitel 1|1802", WorkKey.songKey(one.copy(disc = -1)))
        assertEquals("dir:/musik/buch", WorkKey.forSong(one.copy(album = ""), "audiobook"))
    }

    @Test fun compareClock() {
        assertTrue(ResumeRecord.compareClock(clock(100), clock(200)) < 0)
        assertTrue(ResumeRecord.compareClock(clock(200, 1), clock(200, 0)) > 0)
        assertTrue(ResumeRecord.compareClock(clock(200, 0, "b"), clock(200, 0, "a")) > 0)
        assertEquals(0, ResumeRecord.compareClock(clock(200), clock(200)))
        assertEquals(1234L, ResumeRecord.clockMs(clock(1234)))
    }

    @Test fun expiry() {
        assertFalse(record("w", "podcast", now - 89 * day).isExpired(now))
        assertTrue(record("w", "podcast", now - 91 * day).isExpired(now))
        assertFalse(record("w", "drama", now - 179 * day).isExpired(now))
        assertFalse(record("w", "audiobook", now - 364 * day).isExpired(now))
        assertTrue(record("w", "audiobook", now - 366 * day).isExpired(now))

        val pinned = record("w", "podcast", now - 1000 * day, pinned = true)
        assertFalse(pinned.isExpired(now))
        assertFalse(pinned.isDroppable(now, 30))

        val finished = record("w", "podcast", now - day, ResumeRecord.STATE_FINISHED)
        assertTrue(finished.isExpired(now))
        assertFalse(finished.isDroppable(now, 30))
        assertTrue(record("w", "podcast", now - 31 * day, ResumeRecord.STATE_REMOVED).isDroppable(now, 30))

        assertFalse(record("w", "podcast", now - 100 * day).isDroppable(now, 30))
        assertTrue(record("w", "podcast", now - 121 * day).isDroppable(now, 30))
    }

    @Test fun rewind() {
        assertEquals(3_000L, ResumeRecord.rewindMs(10_000))
        assertEquals(10_000L, ResumeRecord.rewindMs(10 * 60_000L))
        assertEquals(30_000L, ResumeRecord.rewindMs(3 * 60 * 60_000L))
    }

    @Test fun lastWriterWins() {
        val store = ResumeStore(now = { now })
        val local = store.setLocal(record("album:a|b", "audiobook", 0).copy(posMs = 1000), commit = true)
        assertEquals(now, ResumeRecord.clockMs(local.t))
        assertTrue(Regex("^[0-9a-f]{32}$").matches(store.deviceId))
        assertTrue(local.t.endsWith(store.deviceId))
        // Derselbe Eintrag noch einmal ändert nichts.
        assertFalse(store.applyRemote(local))

        assertFalse(store.applyRemote(local.copy(posMs = 5, t = clock(now - 1, 0, "pixel"))))
        assertEquals(1000L, store.get("album:a|b")?.posMs)
        assertTrue(store.applyRemote(local.copy(posMs = 2000, t = clock(now + 1, 0, "pixel"))))
        assertEquals(2000L, store.get("album:a|b")?.posMs)

        // Mehr als einen Tag vor der Uhr: nicht übernehmen.
        assertFalse(store.applyRemote(local.copy(posMs = 3000, t = clock(now + day + 1, 0, "pixel"))))
        assertFalse(store.applyRemote(local.copy(work = "album:c|d", t = clock(now + day + 1, 0, "pixel"))))
        assertNull(store.get("album:c|d"))
        assertEquals(2000L, store.get("album:a|b")?.posMs)

        val first = store.setLocal(record("x", "podcast", 0), commit = false)
        val second = store.setLocal(record("x", "podcast", 0), commit = false)
        assertTrue(ResumeRecord.compareClock(second.t, first.t) > 0)
    }

    @Test fun storedRecordAheadIsReplaced() {
        val store = ResumeStore(now = { now })
        store.load(listOf(record("album:a|b", "audiobook", now + 30 * day)))
        assertEquals(now, ResumeRecord.clockMs(store.setLocal(record("x", "podcast", 0), commit = false).t))
        assertTrue(store.applyRemote(record("album:a|b", "audiobook", now - 1).copy(posMs = 4000)))
        assertEquals(4000L, store.get("album:a|b")?.posMs)
    }

    @Test fun loadAndPrune() {
        val store = ResumeStore(now = { now })
        store.load(
            listOf(
                record("fresh", "podcast", now - 10 * day),
                record("expired", "podcast", now - 100 * day),
                record("old", "podcast", now - 200 * day),
                record("done", "podcast", now - day, ResumeRecord.STATE_FINISHED),
            ),
        )
        assertEquals(3, store.records().size)
        assertNull(store.get("old"))
        assertEquals(listOf("fresh"), store.visible.value.map { it.work })
    }

    @Test fun cap() {
        val store = ResumeStore(now = { now })
        for (i in 0 until ResumeStore.MAX_OPEN + 5) store.applyRemote(record("w$i", "audiobook", now - (1000 - i) * 1000L))
        store.applyRemote(record("pinned", "audiobook", now - 300 * day, pinned = true))
        store.prune()
        assertEquals(ResumeStore.MAX_OPEN + 1, store.records().size)
        assertNull(store.get("w0"))
        assertTrue(store.get("w5") != null)
        assertTrue(store.get("pinned") != null)
    }
}
