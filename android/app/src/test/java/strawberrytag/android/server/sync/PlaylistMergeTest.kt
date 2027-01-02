package strawberrytag.android.server.sync

import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.server.SubsonicClient
import strawberrytag.android.server.sync.PlaylistMerge.Change

class PlaylistMergeTest {
    private fun ids(text: String) = text.map { it.toString() }

    private fun merge(base: String, mine: String, theirs: String) = PlaylistMerge.merge(ids(base), ids(mine), ids(theirs)).joinToString("")

    @Test fun keepsAdditionsAndRemovalsOfBothSides() {
        assertEquals("unverändert auf dem Server", "cab", merge("abc", "cab", "abc"))
        assertEquals("nur der Server", "abx", merge("abc", "abc", "abx"))
        assertEquals("aybcx", merge("abc", "abcx", "aybc"))
        assertEquals("beide am Ende", "abyx", merge("ab", "aby", "abx"))
        assertEquals("hier a weg, dort c weg", "b", merge("abc", "bc", "ab"))
        assertEquals("selbst umsortiert, dort ergänzt", "caxb", merge("abc", "cab", "axbc"))
        assertEquals("dort umsortiert, hier ergänzt", "cxba", merge("abc", "abcx", "cba"))
        assertEquals("beide umsortiert, die eigene gilt", "bac", merge("abc", "bac", "cba"))
    }

    @Test fun aLostAnswerDoesNotAddTwice() = assertEquals("abx", merge("ab", "abx", "abx"))

    @Test fun theSameTitleMayOccurTwice() {
        assertEquals("aab", merge("ab", "aab", "ab"))
        assertEquals("axa", merge("aa", "aa", "axa"))
        assertEquals("ein Vorkommen entfernt", "axb", merge("aab", "ab", "axab"))
    }

    @Test fun usesTheSmallestChange() {
        fun change(from: String, to: String) = PlaylistMerge.change(ids(from), ids(to))
        assertEquals(Change.None, change("ab", "ab"))
        assertEquals(Change.Append(listOf("c")), change("ab", "abc"))
        assertEquals(Change.Remove(listOf(2, 0)), change("abcd", "bd"))
        assertEquals(Change.Remove(listOf(1, 0)), change("ab", ""))
        assertEquals(Change.Replace(ids("ba")), change("ab", "ba"))
    }

    @Test fun queueIsCutAroundTheCurrentTitle() {
        val all: List<String?> = List(2_000) { if (it % 2 == 0) "s$it" else null }
        val cut = QueueSnapshot.of(all, 1_000, 5_000, 1)!!
        assertEquals(QueueSnapshot.MAX, cut.ids.size)
        assertEquals("s1000", cut.ids[cut.index])
        assertEquals(1_000, cut.skipped)
        assertEquals("s1998", QueueSnapshot.of(all, 1_998, 0, 1)!!.let { it.ids[it.index] })
        assertNull("ein Titel vom Gerät läuft", QueueSnapshot.of(all, 1, 0, 1))
        assertEquals(cut.signature, QueueSnapshot.signature(cut.ids, "s1000", 5_400))
    }

    @Test fun parsesQueues() {
        val entry = """"entry":[{"id":"1","title":"a"},{"id":"2","title":"b"},{"id":"1","title":"a"}]"""
        val byId = SubsonicClient.parseQueue(JSONObject("""{"current":"2","position":7000,"changed":"2027-01-02T03:04:05Z","changedBy":"Web",$entry}"""))!!
        assertEquals(1 to 7_000L, byId.index to byId.positionMs)
        assertEquals(2, SubsonicClient.parseQueue(JSONObject("""{"currentIndex":2,$entry}"""))!!.index)
        assertEquals("Titel fehlt", 0, SubsonicClient.parseQueue(JSONObject("""{"current":"9",$entry}"""))!!.index)
        assertNull(SubsonicClient.parseQueue(JSONObject("{}")))
    }

    @Test fun foreignAndSmartPlaylistsAreReadOnly() {
        val lists = SubsonicClient.parsePlaylists(JSONArray("""[{"id":"1","owner":"Anna"},{"id":"2","owner":"bob"},{"id":"3","readonly":true},{"id":"4"}]"""), "anna")
        assertEquals(listOf(false, true, true, false), lists.map { it.readOnly })
    }

    @Test fun deletedPlaylistsStayForThirtyDays() {
        var file: String? = null
        val state = ServerSyncState(null) { file = it }
        state.remember(PlaylistCopy("1", "Reise", listOf("a", "b")))
        state.editPlaylist("1", listOf("a", "b"), listOf("b"))
        state.editPlaylist("1", listOf("b"), listOf("b", "c"))
        assertEquals(PlaylistEdit(listOf("a", "b"), listOf("b", "c")), ServerSyncState(file) {}.edits()["1"])
        state.playlistsSeen(setOf("1"), 1_000)
        assertTrue(state.deletedPlaylists().isEmpty())
        state.playlistsSeen(setOf("2"), 1_000)
        assertEquals("Reise", ServerSyncState(file) {}.deletedPlaylists().single().name)
        assertTrue(state.edits().isEmpty())
        state.playlistsSeen(setOf("2"), 1_000 + 31L * 24 * 60 * 60 * 1000)
        assertTrue(state.deletedPlaylists().isEmpty())
    }

    @Test fun finishesAnInterruptedReplace() {
        val base = (0 until 450).map { it.toString() }
        val mine = base.reversed()
        fun interrupted(current: List<String>) = PlaylistMerge.isInterruptedReplace(base, mine, current, 200)
        assertTrue(interrupted(base + mine.take(200)))
        assertTrue(interrupted(base + mine))
        assertTrue(interrupted(base.take(50) + mine))
        assertFalse(interrupted(base))
        assertFalse(interrupted(mine))
        assertFalse(interrupted(base + "x"))
    }

    @Test fun oneErrorDoesNotStopTheOthers() = kotlinx.coroutines.runBlocking {
        val seen = ArrayList<Int>()
        fun run(code: Int) = kotlinx.coroutines.runBlocking {
            seen.clear()
            runCatching { ServerSync.each(listOf(1, 2, 3)) { seen += it; if (it == 1) throw strawberrytag.android.server.SubsonicException(0, code) } }.isFailure
        }
        assertTrue(run(50))
        assertEquals(listOf(1, 2, 3), seen)
        assertTrue(run(40))
        assertEquals(listOf(1), seen)
    }
}
