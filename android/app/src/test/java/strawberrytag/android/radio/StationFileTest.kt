package strawberrytag.android.radio

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class StationFileTest {
    private fun read(text: String) = StationFile.read(text.toByteArray()).map { it.address.url to it.name }

    @Test
    fun readsPls() {
        val text = "[playlist]\r\nNumberOfEntries=3\r\nFile2=https://b.example/\r\nTitle2=Zwei\r\nFile1=http://a.example:8000/live\r\nTitle1=Eins = gut\r\nLength1=-1\r\nFile3=C:\\Musik\\a.mp3\r\n"
        assertEquals(listOf("https://a.example:8000/live" to "Eins = gut", "https://b.example/" to "Zwei"), read(text))
        assertEquals(listOf("https://a.example/" to ""), read("\uFEFF\n[Playlist]\nfile1 = https://a.example/\n"))
    }

    @Test
    fun readsM3u() {
        assertEquals(
            listOf("https://a.example/live" to "Radio - Eins", "https://b.example/" to ""),
            read("#EXTM3U\n#EXTINF:-1,Radio - Eins\nhttp://a.example/live\nMusik/lied.mp3\n\nhttps://b.example\n"),
        )
    }

    @Test
    fun oldEncodingAndEmptyFiles() {
        val data = "[playlist]\nFile1=https://a.example/\nTitle1=Hörfunk\n".toByteArray(Charsets.ISO_8859_1)
        assertEquals("Hörfunk", StationFile.read(data).single().name)
        for (text in listOf("", "\n", "#EXTM3U\n", "[playlist]\n", "[playlist]\nFile=https://a.example/\n", "<html><body>404</body></html>")) assertTrue(text, read(text).isEmpty())
    }

    @Test
    fun readsDetailsOfStationLists() {
        val entry = StationFile.read("#EXTM3U\n#EXTINF:-1 tvg-logo=\"http://a.example/b,c.png\" group-title=\"Pop, Rock\",Radio, Eins\nhttp://a.example/\n".toByteArray()).single()
        assertEquals("Radio, Eins", entry.name)
        assertEquals("https://a.example/b,c.png", entry.image)
        assertFalse(entry.hls)
        // Stücke eines HLS-Stroms sind keine Sender.
        assertTrue(read("#EXTM3U\n#EXT-X-VERSION:3\n#EXTINF:6,\nhttps://a.example/1.ts\n").isEmpty())
    }

    @Test
    fun exportCanBeReadAgain() {
        val stations = listOf(
            RadioStation("a", "Köln - 1, \"live\"", "https://a.example/?key=1", RadioStation.Source.OWN, image = "https://a.example/b.png"),
            RadioStation("b", "#B\nhttps://x.example/", "https://b.example/live", RadioStation.Source.BROWSER, hls = true),
        )
        val read = StationFile.read(StationFile.write(stations).toByteArray())
        assertEquals(listOf("Köln - 1, \"live\"", "#B https://x.example/"), read.map { it.name })
        assertEquals(stations.map { it.url }, read.map { it.address.url })
        assertEquals(stations.map { it.image }, read.map { it.image })
        assertEquals(listOf(false, true), read.map { it.hls })
        assertTrue(StationFile.read(StationFile.write(emptyList()).toByteArray()).isEmpty())
    }

    @Test
    fun recognizesHls() {
        assertTrue(StationFile.isHls("#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=1\na.m3u8\n".toByteArray()))
        assertFalse(StationFile.isHls("#EXTM3U\n#EXTINF:-1,X\nhttps://a.example/\n".toByteArray()))
    }
}
