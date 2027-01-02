package strawberrytag.android.auto

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.radio.RadioStation

class AutoRadioTest {
    private fun station(id: String, name: String) = RadioStation(id, name, "https://radio.example/$id?key=GEHEIM", RadioStation.Source.OWN)
    private val stations = listOf(station("own-1", "Jazz Radio"), station("own-2", "Radio Jazz Berlin"), station("own-3", "Klassik"))

    @Test fun theTabNeedsFavorites() {
        assertTrue(AutoServer.tabs(radio = false, server = false).none { it.id == AutoId.RADIO })
        assertEquals(AutoId.RADIO, AutoServer.tabs(radio = true, server = false).last().id)
    }

    @Test fun entriesLeadBackToTheirStationWithoutTheAddress() {
        val entries = AutoRadio.entries(stations)
        assertEquals(stations, entries.map { AutoRadio.find(stations, it.id) })
        assertTrue(entries.all { it.playable && "GEHEIM" !in it.toString() })
        assertNull(AutoRadio.find(stations, AutoId.of(AutoId.STATION, "own-9")))
        assertNull(AutoRadio.find(stations, AutoId.of(AutoId.ALBUM, "own-1")))
    }

    @Test fun longListsAreCut() = assertEquals(AutoTree.LIMIT, AutoRadio.entries(List(500) { station("own-$it", "S $it") }).size)

    @Test fun searchFindsStationsByName() {
        assertEquals(listOf("own-1" to AutoRadio.EXACT, "own-2" to 3), AutoRadio.search(stations, "jazz radio").map { it.first.id to it.second })
        assertEquals(emptyList<Any>(), AutoRadio.search(stations, "  "))
        assertEquals(emptyList<Any>(), AutoRadio.search(stations, "Metal"))
    }

    @Test fun onlyStationPathsAreImages() {
        assertEquals("own-1", CoverProvider.stationId(listOf("station", "own-1")))
        assertNull(CoverProvider.stationId(listOf("station", "own-1", "x")))
        assertNull(CoverProvider.stationId(listOf("song", "1")))
    }
}
