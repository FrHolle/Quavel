package strawberrytag.android.radio

import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.runBlocking
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test
import strawberrytag.android.radio.RadioException.Reason

class RadioBrowserTest {
    private val serverList = """[{"ip":"::1","name":"a1.api.radio-browser.info"},{"ip":"1.2.3.4","name":"a1.api.radio-browser.info"},
        {"name":"b1.api.radio-browser.info"},{"name":"boese.example"},{"name":"x/../y.api.radio-browser.info"},{"name":null},7]"""

    private fun uuid(n: Int) = "00000000-0000-0000-0000-%012d".format(n)

    private fun entry(n: Int, edit: JSONObject.() -> Unit = {}): JSONObject = JSONObject()
        .put("stationuuid", uuid(n)).put("name", "Sender $n").put("url", "https://r$n.example/a.pls").put("url_resolved", "https://r$n.example/live").apply(edit)

    private fun parse(vararg entries: Any) = RadioBrowser.parse(JSONArray(entries.toList()))

    /** Verzeichnis ohne Netz: beantwortet die Serverliste selbst und merkt sich alle Abrufe. */
    private class Fake(val servers: String, val answer: (String) -> String) {
        val asked = ArrayList<String>()
        val browser = RadioBrowser({ url -> asked += url; if (url.endsWith("/json/servers")) servers else answer(url) }, { it })
    }

    @Test
    fun onlyServersOfTheDirectoryCount() {
        assertEquals(listOf("a1.api.radio-browser.info", "b1.api.radio-browser.info"), RadioBrowser.parseServers(serverList))
    }

    @Test
    fun readsStation() {
        val station = parse(entry(1) {
            put("name", " Radio\tEins ").put("url_resolved", "http://r.example:8000/live").put("hls", 1).put("codec", "AAC+").put("bitrate", 128)
            put("countrycode", "de").put("favicon", "http://r.example/bild.png").put("homepage", "https://r.example").put("tags", "pop,,rock, pop")
        }).single()
        assertEquals(
            RadioStation(
                "rb-" + uuid(1), "Radio Eins", "https://r.example:8000/live", RadioStation.Source.BROWSER, upgraded = true, hls = true,
                homepage = "https://r.example/", image = "https://r.example/bild.png", codec = "AAC+", bitrate = 128, country = "DE", tags = listOf("pop", "rock"),
            ),
            station,
        )
    }

    @Test
    fun missingAndUnknownFieldsDoNotHurt() {
        val station = parse(entry(1) { put("codec", "UNKNOWN").put("bitrate", -5).put("favicon", JSONObject.NULL).put("tags", JSONObject.NULL).put("countrycode", "") }).single()
        assertEquals(RadioStation("rb-" + uuid(1), "Sender 1", "https://r1.example/live", RadioStation.Source.BROWSER), station)
        // Ohne aufgelöste Adresse zählt die eingetragene, wenn sie direkt zum Ton führt.
        assertEquals("https://x.example/live", parse(entry(1) { put("url_resolved", JSONObject.NULL).put("url", "https://x.example/live") }).single().url)
        assertTrue(
            parse(
                JSONObject(), "text", entry(1) { put("name", JSONObject.NULL) }, entry(2) { put("stationuuid", "../x") },
                entry(3) { put("url_resolved", "") }, entry(4) { put("url", "rtsp://a").put("url_resolved", "mms://a") },
            ).isEmpty(),
        )
        assertEquals(1, parse(entry(1), entry(2) { put("url_resolved", "https://r1.example/live") }).size)
    }

    @Test
    fun excludedProviderIsLeftOut() {
        assertTrue(
            parse(
                entry(1) { put("url_resolved", "https://ice6.somafm.com/x") }, entry(2) { put("url", "http://SomaFM.com/x.pls") },
                entry(3) { put("homepage", "https://somafm.com/") }, entry(4) { put("name", "SomaFM - Dubstep") }, entry(5) { put("name", "Soma FM") },
            ).isEmpty(),
        )
        assertEquals(2, parse(entry(1) { put("homepage", "https://notsomafm.com/") }, entry(2) { put("name", "Somalia FM") }).size)
    }

    @Test
    fun searchSendsOnlyWhatWasEntered() = runBlocking {
        val fake = Fake(serverList) { JSONArray(listOf(entry(1))).toString() }
        val page = fake.browser.search("Köln & Bonn", country = "de", tag = "pop")
        assertEquals(1, page.stations.size)
        assertNull(page.nextOffset)
        assertEquals("https://all.api.radio-browser.info/json/servers", fake.asked[0])
        assertEquals(
            "https://a1.api.radio-browser.info/json/stations/search?name=K%C3%B6ln+%26+Bonn&countrycode=DE&tag=pop&hidebroken=true&order=clickcount&reverse=true&offset=0&limit=50",
            fake.asked[1],
        )
    }

    @Test
    fun emptySearchAsksNobody() = runBlocking {
        val fake = Fake(serverList) { "[]" }
        assertEquals(RadioBrowser.Page(emptyList(), null), fake.browser.search(" "))
        assertTrue(fake.asked.isEmpty())
    }

    @Test
    fun fullPageHasANextOneEvenIfStationsAreLeftOut() = runBlocking {
        val fake = Fake(serverList) { JSONArray((1..50).map { n -> entry(n) { if (n == 1) put("name", "SomaFM") } }).toString() }
        val page = fake.browser.search("x", offset = 50)
        assertEquals(49, page.stations.size)
        assertEquals(100, page.nextOffset)
    }

    @Test
    fun nextServerTakesOverAndStaysFirst() = runBlocking {
        val fake = Fake(serverList) { if ("//a1." in it) throw RadioException(Reason.UNREACHABLE) else "[]" }
        fake.browser.search("x")
        fake.browser.search("y")
        assertEquals(listOf("all", "a1", "b1", "b1"), fake.asked.map { it.removePrefix("https://").substringBefore('.') })
    }

    @Test
    fun brokenAnswersAreReported() = runBlocking {
        for ((answer, reason) in listOf<Pair<() -> String, Reason>>({ "<html>" } to Reason.BAD_RESPONSE, { throw RadioException(Reason.UNREACHABLE) } to Reason.UNREACHABLE)) {
            val fake = Fake(serverList) { answer() }
            try {
                fake.browser.search("x")
                fail()
            } catch (e: RadioException) {
                assertEquals(reason, e.reason)
            }
        }
        for (servers in listOf("[]", "kaputt")) try {
            Fake(servers) { "[]" }.browser.search("x")
            fail()
        } catch (e: RadioException) {
            assertEquals(Reason.BAD_RESPONSE, e.reason)
        }
    }

    @Test
    fun startIsReportedOnlyForStationsOfTheDirectory() = runBlocking {
        val fake = Fake(serverList) { throw RadioException(Reason.UNREACHABLE) }
        val station = parse(entry(1)).single()
        fake.browser.reportStart(station.copy(source = RadioStation.Source.OWN))
        fake.browser.reportStart(station.copy(id = "rb-../../x"))
        assertTrue(fake.asked.isEmpty())
        // Fehler bleiben ohne Folgen.
        fake.browser.reportStart(station)
        assertEquals("https://a1.api.radio-browser.info/json/url/" + uuid(1), fake.asked[1])
    }

    @Test
    fun cancellingIsNotAnError() = runBlocking {
        val fake = Fake(serverList) { throw CancellationException() }
        var cancelled = false
        try { fake.browser.reportStart(parse(entry(1)).single()) } catch (_: CancellationException) { cancelled = true }
        assertTrue(cancelled)
        assertFalse(fake.asked.any { "//b1." in it })
    }

    @Test
    fun entriesDoNotLeadIntoTheOwnNetwork() {
        assertTrue(parse(entry(1) { put("url_resolved", "http://192.168.0.1/live") }, entry(2) { put("url_resolved", "https://localhost/") }).isEmpty())
        assertEquals("", parse(entry(3) { put("favicon", "http://10.0.0.1/reboot") }).single().image)
    }

    @Test
    fun deeplyNestedAnswerIsABadResponse() {
        val fake = Fake(serverList) { "[".repeat(1_000_000) }
        try {
            runBlocking { fake.browser.search("x") }
            fail("Fehler erwartet")
        } catch (e: RadioException) {
            assertEquals(Reason.BAD_RESPONSE, e.reason)
        }
    }

    @Test
    fun hiddenCharactersAreRemovedFromNames() {
        assertEquals("Radio Eins", parse(entry(1) { put("name", "Ra\u202Edio\u200B \u2066Eins\uFEFF") }).single().name)
        assertEquals("\uD83D\uDC69\u200D\uD83C\uDFA4", RadioStation.cleanName("\uD83D\uDC69\u200D\uD83C\uDFA4"))
    }

    @Test
    fun slowAnswerIsAborted() {
        var ms = 0L
        val slow = object : java.io.InputStream() {
            override fun read(): Int { ms += 1000; return 'x'.code }
            override fun read(b: ByteArray, off: Int, len: Int): Int { b[off] = read().toByte(); return 1 }
        }
        try {
            RadioHttp.TimeLimited(slow, 5000) { ms }.readBytes()
            fail("Fehler erwartet")
        } catch (_: java.net.SocketTimeoutException) {
        }
        assertEquals(6000, ms)
    }
}
