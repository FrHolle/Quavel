package strawberrytag.android.radio

import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import strawberrytag.android.radio.RadioException.Reason

class OwnStationTest {
    private fun create(name: String, input: String, fetch: (String) -> ByteArray? = { error("kein Abruf erwartet") }) =
        runBlocking { OwnStation.create(name, input) { fetch(it) } }

    private fun reason(input: String, fetch: (String) -> ByteArray? = { error("kein Abruf erwartet") }): Reason = try {
        create("x", input, fetch)
        throw AssertionError("Fehler erwartet")
    } catch (e: RadioException) {
        assertFalse(e.toString().contains("example"))
        e.reason
    }

    @Test
    fun directAddressNeedsNoRequest() {
        val station = create(" Mein \n Sender ", "http://radio.example/live?key=geheim")
        assertEquals("Mein Sender", station.name)
        assertEquals("https://radio.example/live?key=geheim", station.url)
        assertTrue(station.upgraded)
        assertTrue(station.mediaId.startsWith("radio:own-"))
        assertEquals(station.id, RadioStation.idOf(station.mediaId))
        // Der Schlüssel in der Adresse darf in keinem Protokoll landen.
        assertFalse(station.toString().contains("geheim"))
        assertEquals("radio.example", create("", "radio.example/live").name)
        assertTrue(create("", "https://radio.example/live.m3u8").hls)
    }

    @Test
    fun stationFileIsResolved() {
        val file = "[playlist]\nFile1=a.mp3\nFile2=http://ton.example:8000/\nTitle2=Aus der Datei\n".toByteArray()
        val station = create("", "https://radio.example/a.pls") { file }
        assertEquals("https://ton.example:8000/", station.url)
        assertEquals("Aus der Datei", station.name)
        assertEquals("Eigener", create("Eigener", "https://radio.example/a.pls") { file }.name)
    }

    @Test
    fun stationFileMayBeStreamOrHls() {
        assertEquals("https://radio.example/a.m3u", create("", "https://radio.example/a.m3u") { null }.url)
        val hls = create("", "https://radio.example/a.m3u") { "#EXTM3U\n#EXT-X-VERSION:3\n".toByteArray() }
        assertEquals("https://radio.example/a.m3u", hls.url)
        assertTrue(hls.hls)
    }

    @Test
    fun errorsSayWhatHappened() {
        assertEquals(Reason.BAD_ADDRESS, reason("file:///a.pls"))
        assertEquals(Reason.NOT_FOUND, reason("https://radio.example/a.pls") { ByteArray(0) })
        assertEquals(Reason.TOO_LARGE, reason("https://radio.example/a.pls") { throw RadioException(Reason.TOO_LARGE) })
        assertEquals(Reason.UNREACHABLE, reason("https://radio.example/a.pls") { throw RadioException(Reason.UNREACHABLE) })
        assertEquals(Reason.NO_HTTPS, reason("http://radio.example/a.pls") { throw RadioException(Reason.UNREACHABLE) })
    }

    @Test
    fun importAsksOnlyForStationFiles() = runBlocking {
        val entries = StationFile.read("#EXTINF:-1 tvg-logo=\"https://a.example/b.png\",A\nhttp://a.example/\nhttp://b.example/b.pls\nhttps://c.example/c.pls\n".toByteArray())
        val asked = ArrayList<String>()
        val result = OwnStation.import(entries) { url ->
            asked += url
            if ("//b." in url) "[playlist]\nFile1=https://ton.example/\n".toByteArray() else throw RadioException(Reason.UNREACHABLE)
        }
        assertEquals(listOf("https://b.example/b.pls", "https://c.example/c.pls"), asked)
        assertEquals(listOf("https://a.example/", "https://ton.example/"), result.stations.map { it.url })
        assertEquals("https://a.example/b.png", result.stations[0].image)
        assertEquals(1, result.failed)
        assertEquals(2, result.stations.map { it.id }.toSet().size)
    }

    @Test
    fun listsAreNotAudio() {
        for (type in listOf("audio/mpeg", "audio/aacp; charset=x", "application/ogg")) assertTrue(type, RadioHttp.isAudio(type))
        for (type in listOf(null, "", "audio/x-mpegurl", "audio/x-scpls", "application/pls+xml", "text/html")) assertFalse(type, RadioHttp.isAudio(type))
    }

    @Test
    fun importLimitsTheRequests() {
        val lines = (1..150).joinToString("\n") { "https://r$it.example/a.pls" }
        var fetches = 0
        val result = runBlocking {
            OwnStation.import(StationFile.read(lines.toByteArray())) { fetches++; "[playlist]\nFile1=https://ton$fetches.example/\n".toByteArray() }
        }
        assertEquals(OwnStation.MAX_IMPORT_FETCHES, fetches)
        assertEquals(OwnStation.MAX_IMPORT_FETCHES, result.stations.size)
        assertEquals(50, result.failed)
    }
}
