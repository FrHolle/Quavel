package strawberrytag.android.playback

import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.resume.ItemFiles

class QueueFileTest {
    private fun names(json: String) = QueueFile.namesFromJson(JSONObject(json))

    @Test fun readsTheNamesOfAnItem() =
        assertEquals(ItemFiles.Names("a.m4b", "Buch/"), names("""{"display_name":"a.m4b","relative_path":"Buch/"}"""))

    @Test fun readsTheNamesOfOlderVersions() = assertEquals(
        ItemFiles.Names("a.m4b", "Buch/"),
        names("""{"extras":{"display_name":{"type":"s","value":"a.m4b"},"relative_path":{"type":"s","value":"Buch/"}}}"""),
    )

    @Test fun itemsWithoutNames() = assertNull(names("""{"id":"1"}"""))

    @Test fun openedFilesGetTheirOwnId() {
        assertTrue(isOpenedId(openedId()))
        assertFalse(isOpenedId("12"))
        assertFalse(isOpenedId("-12"))
    }
}
