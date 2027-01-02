package strawberrytag.android.radio

import org.json.JSONException
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test

class RadioListTest {
    private fun station(id: String, source: RadioStation.Source = RadioStation.Source.BROWSER, url: String = "https://$id.example/") = RadioStation(id, "Sender $id", url, source)
    private val own = station("o", RadioStation.Source.OWN)

    @Test
    fun ownStationsStayWithoutHeart() {
        var list = RadioList().withOwn(own).withFavorite(station("a"), true).withFavorite(own, true)
        assertEquals(listOf("o", "a"), list.favorites.map { it.id })
        list = list.withFavorite(own, false).withFavorite(station("a"), false)
        assertEquals(listOf(own), list.own)
        assertTrue(list.favorites.isEmpty())
        assertEquals(1, list.saved.size)
        assertTrue(list.without("o").saved.isEmpty())
    }

    @Test
    fun sameAddressIsTheSameFavorite() {
        val list = RadioList().withFavorite(station("a"), true)
        val fromServer = station("s", RadioStation.Source.SERVER, url = "https://a.example/")
        assertTrue(list.isFavorite(fromServer))
        assertEquals(list, list.withFavorite(fromServer, true))
        assertTrue(list.withFavorite(fromServer, false).saved.isEmpty())
        assertFalse(list.isFavorite(station("b")))
    }

    @Test
    fun editingKeepsPlaceAndHeart() {
        val list = RadioList().withOwn(own).withFavorite(own, true).withFavorite(station("a"), true).withOwn(own.copy(name = "Neu"))
        assertEquals(listOf("Neu", "Sender a"), list.favorites.map { it.name })
    }

    @Test
    fun importAddsOnlyNewAddresses() {
        val list = RadioList().withFavorite(station("a"), true)
        val new = station("n", RadioStation.Source.OWN)
        val result = list.withImported(listOf(station("x", RadioStation.Source.OWN, url = "https://a.example/"), new, new.copy(id = "n2")))
        assertEquals(listOf("a", "n"), result.saved.map { it.station.id })
        assertEquals(1, result.favorites.size)
        assertEquals(result, result.withImported(listOf(new)))
        assertEquals(RadioList.MAX, list.withImported((1..2000).map { station("$it", RadioStation.Source.OWN) }).saved.size)
    }

    @Test
    fun listIsLimited() {
        val full = RadioList((1..RadioList.MAX).map { RadioList.Saved(station("$it"), true) })
        assertEquals(full, full.withFavorite(station("x"), true))
        assertEquals(full, full.withOwn(own))
    }

    @Test
    fun savesAndLoads() {
        val rich = station("a").copy(upgraded = true, hls = true, homepage = "https://h.example/", image = "https://h.example/b.png", codec = "AAC", bitrate = 96, country = "DE", tags = listOf("pop", "jazz"))
        val list = RadioList().withFavorite(rich, true).withOwn(own).withFavorite(station("s", RadioStation.Source.SERVER), true)
        assertEquals(list, RadioList.fromJson(list.toJson()))
    }

    @Test
    fun uselessEntriesAreSkipped() {
        fun entry(edit: JSONObject.() -> Unit) = own.toJson().put("favorite", true).apply(edit)
        val text = JSONObject().put("version", 1).put("stations", org.json.JSONArray(listOf(
            entry { }, entry { }, entry { put("id", "") }, entry { put("id", "2").put("url", "file:///a") }, entry { put("id", "3").put("source", "neu") },
            entry { put("id", "4").put("source", "browser").put("favorite", false) }, entry { put("id", "5").put("image", "http://h.example/b.png").put("name", JSONObject.NULL) }, 5,
        ))).toString()
        val list = RadioList.fromJson(text)
        assertEquals(listOf("o", "5"), list.saved.map { it.station.id })
        assertEquals("", list.find("5")!!.image)
        assertEquals("o.example", list.find("5")!!.name)
        for (bad in listOf("", "[]", "{}", """{"version":2,"stations":[]}""")) assertThrows(bad, JSONException::class.java) { RadioList.fromJson(bad) }
    }

    @Test
    fun mediaIdsAreRecognized() {
        assertEquals("a", RadioStation.idOf("radio:a"))
        for (id in listOf("", "radio:", "42", "-7", "Radio:a")) assertEquals(id, null, RadioStation.idOf(id))
    }

    @Test
    fun storedHomepageMustBeAWebAddress() {
        fun homepage(text: String) = stationFromJson(own.copy(homepage = text).toJson())!!.homepage
        assertEquals("https://radio.example/", homepage("http://radio.example/"))
        for (bad in listOf("javascript:alert(1)", "intent://x#Intent;end", "file:///sdcard/a", "")) assertEquals("", homepage(bad))
    }

    @Test fun aBackupAddsStationsAndKeepsTheOwnOnes() {
        fun own(id: String, name: String = id) = RadioStation(id, name, "https://radio.example/${id.takeLast(1)}", RadioStation.Source.OWN)
        val now = RadioList(listOf(RadioList.Saved(own("own-1", "Mein Name"), false)))
        val merged = now.withBackup(RadioList(listOf(RadioList.Saved(own("alt-1"), true), RadioList.Saved(own("own-2"), false))))
        assertEquals(listOf("Mein Name" to true, "own-2" to false), merged.saved.map { it.station.name to it.favorite })
    }

    @Test fun uselessCountriesAreLeftOut() {
        assertEquals("DE", RadioStation.countryCode("de"))
        for (bad in listOf("", "D", "1!", "DEU", "Ä1")) assertEquals("", RadioStation.countryCode(bad))
    }
}
