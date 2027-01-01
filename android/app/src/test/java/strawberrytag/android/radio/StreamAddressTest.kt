package strawberrytag.android.radio

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class StreamAddressTest {
    private fun url(input: String) = StreamAddress.parse(input)?.url

    @Test
    fun httpBecomesHttps() {
        assertEquals("https://radio.example/live.mp3", url("http://radio.example/live.mp3"))
        assertEquals("https://radio.example/live", url("HTTP://Radio.Example:80/live"))
        assertEquals("https://radio.example:8000/;stream?a=1&b=%20x", url("http://radio.example:8000/;stream?a=1&b=%20x"))
        assertTrue(StreamAddress.parse("http://radio.example/")!!.upgraded)
        assertFalse(StreamAddress.parse("https://radio.example/")!!.upgraded)
    }

    @Test
    fun schemeAndPathMayBeMissing() {
        assertEquals("https://radio.example/", url(" radio.example "))
        assertEquals("https://radio.example:8443/live", url("radio.example:8443/live"))
        assertEquals("https://radio.example/?id=3", url("https://radio.example?id=3"))
        // Port 80 ist nur bei http der übliche.
        assertEquals("https://radio.example:80/", url("https://radio.example:80/"))
        assertEquals("https://radio.example/", url("https://radio.example:443/#live"))
    }

    @Test
    fun umlautsAndSpacesAreEncoded() {
        assertEquals("https://xn--mller-kva.example/h%C3%B6ren%20jetzt", url("http://müller.example/hören jetzt"))
        assertEquals("https://[2001:db8::1]:8000/a", url("http://[2001:DB8::1]:8000/a"))
    }

    @Test
    fun otherAddressesAreRejected() {
        for (bad in listOf(
            "", "   ", "file:///sdcard/a.mp3", "ftp://radio.example/a", "content://media/1", "rtsp://radio.example/a", "strawberrytag-server://track?id=1",
            "javascript:alert(1)", "http://", "https:///pfad", "http://anna:geheim@radio.example/", "http://@radio.example/", "http://radio.example:99999/",
            "http://radio.example:0/", "https://radio..example/", "https://radio.example/a\r\nX: y", "https://a b/", "https://radio.example\\@evil.example/",
            "https://radio.example/" + "a".repeat(5000),
        )) assertNull(bad, url(bad))
    }

    @Test
    fun kindComesFromThePathOnly() {
        assertTrue(StreamAddress.parse("https://r.example/a.M3U?x=1")!!.isStationFile)
        assertTrue(StreamAddress.parse("https://r.example/a.pls")!!.isStationFile)
        assertFalse(StreamAddress.parse("https://r.example/a?file=b.pls")!!.isStationFile)
        assertFalse(StreamAddress.parse("https://r.example/a.m3u8")!!.isStationFile)
        assertTrue(StreamAddress.parse("https://r.example/a.m3u8?x=1")!!.isHls)
        // Ein Rechnername ist kein Pfad.
        assertFalse(StreamAddress.parse("https://radio.pls")!!.isStationFile)
    }

    @Test
    fun knowsAddressesOfTheOwnNetwork() {
        for (local in listOf(
            "localhost", "nas", "nas.local", "router.fritz.box", "127.0.0.1", "10.1.2.3", "192.168.1.5:8000", "172.16.0.1", "172.31.9.9", "169.254.1.1",
            "100.64.0.1", "0.0.0.0", "224.0.0.1", "2130706433", "127.1", "0177.0.0.1", "0x7f.0.0.1", "127.0.0.1.", "[::1]", "[fe80::1]", "[fd00::1]", "[::ffff:127.0.0.1]",
        )) assertTrue(local, StreamAddress.parse("http://$local/live")!!.isLocal)
        for (public in listOf("radio.example", "8.8.8.8", "172.32.0.1", "192.169.1.1", "100.128.0.1", "10.radio.example", "[2001:db8::1]")) {
            assertFalse(public, StreamAddress.parse("http://$public/live")!!.isLocal)
        }
    }
}
