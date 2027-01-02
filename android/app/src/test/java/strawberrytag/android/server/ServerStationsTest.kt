package strawberrytag.android.server

import org.json.JSONArray
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.radio.RadioStation
import strawberrytag.android.radio.stationFromJson
import strawberrytag.android.radio.toJson

class ServerStationsTest {
    private val stations = SubsonicClient.parseStations(
        JSONArray("""[{"id":"1","name":"Eins","streamUrl":"http://radio.example:8000/a?x=1","homePageUrl":"https://radio.example","coverArt":"ir-1"},{"id":"2","name":"Ohne Adresse"},{"name":"Ohne Kennung","streamUrl":"https://x.example"}]"""),
    )

    @Test fun theStreamAddressGetsNoLogin() {
        val station = ServerLibrary.serverStation(stations.single(), "strawberrytag-server://cover?id=ir-1")!!
        assertEquals("https://radio.example:8000/a?x=1", station.url)
        assertEquals(RadioStation.Source.SERVER, station.source)
        assertTrue(station.upgraded)
        assertEquals(station, stationFromJson(station.toJson()))
    }

    @Test fun onlyServerStationsKeepAServerImage() {
        val station = ServerLibrary.serverStation(stations.single(), "strawberrytag-server://cover?id=ir-1")!!
        assertEquals("", stationFromJson(station.copy(source = RadioStation.Source.OWN).toJson())!!.image)
    }

    @Test fun stationsInTheOwnNetworkAreAllowed() {
        val s = ServerLibrary.serverStation(ServerStation("3", "", "https://192.168.1.5/live.m3u8", "", ""), "")!!
        assertEquals("192.168.1.5", s.name)
        assertTrue(s.hls)
        assertFalse(s.upgraded)
    }

    @Test fun uselessAddressesAndOldServersGiveNothing() {
        assertNull(ServerLibrary.serverStation(ServerStation("4", "x", "file:///etc/hosts", "", ""), ""))
        assertEquals(0, SubsonicClient.parseStations(null).size)
    }
}
