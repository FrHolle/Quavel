package strawberrytag.android.data

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

class TagCacheTest {
    @Test fun roundTripAndDamage() {
        val file = File.createTempFile("tags", ".bin")
        try {
            val cache = TagCache(file)
            assertTrue(cache.load().isEmpty())
            cache.save(mapOf(5L to TagCache.Entry("a|1", mapOf("title" to "Größe ♥", "year" to "2001")), 6L to TagCache.Entry("b", emptyMap())))
            val loaded = cache.load()
            assertEquals(setOf(5L, 6L), loaded.keys)
            assertEquals("a|1", loaded.getValue(5).stamp)
            assertEquals(mapOf("title" to "Größe ♥", "year" to "2001"), loaded.getValue(5).tags)
            file.writeBytes(file.readBytes().copyOf(20))
            assertTrue(cache.load().isEmpty())
        } finally {
            file.delete()
        }
    }
}
