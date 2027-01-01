package strawberrytag.android.data

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test

class AlbumFolderTest {
    private fun image(name: String) = AlbumFolder.Image("primary:Music/A/$name", name, 1, 0)
    private fun pick(vararg sizes: Pair<String, Long>): String? {
        val pixels = sizes.toMap()
        return AlbumFolder.pick(sizes.map { image(it.first) }) { pixels.getValue(it.name) }?.name
    }

    @Test
    fun picksLikeTheDesktop() {
        assertEquals("Front.gif", pick("Cover.jpg" to 900, "Front.gif" to 100, "zzz.png" to 5000))
        assertEquals("cover.webp", pick("back.jpg" to 900, "cover.webp" to 100))
        // Bei mehreren passenden gewinnt das größte, ohne passenden Namen das größte von allen.
        assertEquals("cover-big.jxl", pick("cover.jpg" to 100, "cover-big.jxl" to 400))
        assertEquals("b.avif", pick("a.jpg" to 100, "b.avif" to 400))
    }

    @Test
    fun skipsUnreadableImages() {
        assertEquals("cover.gif", pick("front.jpg" to 0, "cover.gif" to 100))
        assertEquals("other.png", pick("front.jpg" to 0, "cover.gif" to 0, "other.png" to 1))
        assertNull(pick("front.jpg" to 0, "cover.gif" to 0))
        assertNull(pick())
    }

    @Test
    fun singleImageIsNotRead() {
        assertEquals("x.gif", AlbumFolder.pick(listOf(image("x.gif"))) { fail("gelesen"); 0 }?.name)
    }

    @Test
    fun recognizesImages() {
        for (name in listOf("cover.JPG", "a.jpeg", "a.png", "a.gif", "a.webp", "a.avif", "a.jxl")) assertTrue(name, AlbumFolder.isImage(name))
        for (name in listOf(".cover.jpg", "cover", "cover.mp3", "jpg", "cover.jpg.part", "")) assertFalse(name, AlbumFolder.isImage(name))
    }

    @Test
    fun knowsWhenTheSystemShowsTheSameImage() {
        fun differs(cover: String, vararg all: String) = AlbumFolder.systemMayDiffer(all.map(::image), image(cover))
        assertFalse(differs("cover.jpg", "cover.jpg"))
        assertFalse(differs("cover.jpg", "cover.jpg", "back.gif"))
        assertTrue(differs("cover.jpg", "cover.jpg", "back.png"))
        assertTrue(differs("cover.gif", "cover.gif", "back.jpg"))
        // Ohne JPEG und PNG findet das System nichts im Ordner.
        assertFalse(differs("cover.gif", "cover.gif", "back.webp"))
    }

    @Test
    fun buildsDocumentIds() {
        assertEquals("primary:Music/A", AlbumFolder.documentId("external_primary", "Music/A/"))
        assertEquals("1A2B-3C4D:Music", AlbumFolder.documentId("1a2b-3c4d", "Music/"))
        assertNull(AlbumFolder.documentId(null, "Music/"))
        assertNull(AlbumFolder.documentId("external_primary", null))
    }

    @Test
    fun staysInsideTheChosenFolder() {
        assertTrue(AlbumFolder.inTree("primary:Music", "primary:Music"))
        assertTrue(AlbumFolder.inTree("primary:Music", "primary:Music/A/B"))
        assertTrue(AlbumFolder.inTree("1A2B-3C4D:", "1A2B-3C4D:Music/A"))
        assertFalse(AlbumFolder.inTree("primary:Music", "primary:Music2/A"))
        assertFalse(AlbumFolder.inTree("primary:Music", "1A2B-3C4D:Music/A"))
        assertFalse(AlbumFolder.inTree("primary:Music/A", "primary:Music"))
    }
}
