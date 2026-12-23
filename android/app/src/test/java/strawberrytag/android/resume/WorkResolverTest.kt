package strawberrytag.android.resume

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** Gleiche Fälle wie in `tests/src/resume_test.cpp` am Desktop. */
class WorkResolverTest {
    private val now = 1_800_000_000_000L
    private val bookKey = "album:erzählerin|das buch"

    private fun song(genre: String, track: Int, seconds: Int, album: String = "Das Buch") = WorkInput(
        title = "Kapitel $track", album = album, albumArtist = "Erzählerin", artist = "", genre = genre,
        track = track, disc = 1, durationMs = seconds * 1000L, fileName = "$track.mp3", folder = "Music/buch",
    )

    private fun record(work: String, tMs: Long, state: String = ResumeRecord.STATE_IN_PROGRESS) =
        ResumeRecord(work, "audiobook", "mb:1", posMs = 60_000, state = state, t = "%013d-0000-pixel".format(java.util.Locale.ROOT, tMs))

    @Test fun albumDecides() {
        val first = song("Hörbuch; Folk Rock", 1, 115).copy(musicbrainzAlbumId = "abc")
        val chapter = song("Hörbuch", 2, 243)
        val music = song("Folk Rock", 3, 161)
        val resolver = WorkResolver(library = listOf(first, chapter, music))
        val info = resolver.resolve(first)!!
        assertEquals("audiobook", info.kind)
        assertEquals(bookKey, info.work)
        assertFalse(info.musicTrack)
        assertEquals(info.work, resolver.resolve(chapter)?.work)
        assertEquals(info.work, resolver.resolve(music)?.work)
        assertTrue(resolver.resolve(music)!!.musicTrack)
        assertTrue(resolver.isSameWork(music, info))
        assertFalse(resolver.isSameWork(song("Hörbuch", 1, 100, "Anderes"), info))
        // Ohne Bibliothek entscheidet die Warteschlange.
        assertEquals(info.work, WorkResolver().resolve(music) { listOf(first, chapter, music) }?.work)
        assertNull(WorkResolver().resolve(music))
    }

    @Test fun mostlyMusicIsMusic() {
        val spoken = song("Hörspiel", 1, 100)
        val music = song("Rock", 2, 100)
        assertNull(WorkResolver(library = listOf(spoken, music)).resolve(spoken))
        assertEquals("drama", WorkResolver.kindOfAlbum(listOf(song("Hörspiel", 1, 101), music)))
        assertEquals("", WorkResolver.kindOfAlbum(listOf(song("Hörspiel", 1, 0), music)))
        assertNotNull(WorkResolver().resolve(spoken))
    }

    @Test fun marksComeFirst() {
        val music = song("Rock", 1, 100)
        val marks = WorkMarks().withAlbum(WorkKey.albumKey(music), "audiobook").withFolder("Music/", WorkMarks.MUSIC)
        val resolver = WorkResolver(marks = marks)
        assertEquals("audiobook", resolver.resolve(music)?.kind)
        assertNull(resolver.resolve(song("Hörbuch", 1, 100, "Kapitel")))

        val nested = marks.withFolder("Music/buch", "drama")
        assertEquals("drama", nested.folder("Music/buch/cd 1/"))
        assertEquals("music", nested.folder("Music/buch 2"))
        assertEquals("", nested.folder("Music2"))
        assertEquals("music", nested.withFolder("Music/buch", "").folder("Music/buch"))
    }

    @Test fun alternativeKeys() {
        val chapter = song("Hörbuch", 1, 100).copy(musicbrainzAlbumId = "abc", musicbrainzTrackId = "t1")
        val info = WorkResolver(library = listOf(chapter)).resolve(chapter)!!
        assertEquals("mbalbum:abc", info.work)
        assertEquals(bookKey, info.workAlt)
        assertEquals("mb:t1", info.track)

        val store = ResumeStore(now = { now })
        val desktop = record(info.work, now - 2000).copy(workAlt = info.workAlt, track = info.track, trackAlt = info.trackAlt)
        assertTrue(store.applyRemote(desktop))
        // Dieses Gerät kennt nur die Tags und findet den Eintrag trotzdem.
        assertEquals(info.work, store.find(bookKey, "")?.work)
        assertTrue(desktop.isTrack(info.trackAlt, ""))

        assertTrue(store.applyRemote(record(bookKey, now - 1000)))
        assertEquals(bookKey, store.find(info.work, info.workAlt)?.work)
        assertEquals(listOf(bookKey), store.visible.value.map { it.work })
        assertTrue(store.applyRemote(record(bookKey, now - 500, ResumeRecord.STATE_FINISHED)))
        assertTrue(store.visible.value.isEmpty())

        assertFalse(desktop.isSameWork("mbalbum:def", info.workAlt))
    }
}
