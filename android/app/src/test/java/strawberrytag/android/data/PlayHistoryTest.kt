package strawberrytag.android.data

import org.junit.Assert.assertEquals
import org.junit.Test
import strawberrytag.android.data.PlayHistory.Companion.withPlayed

class PlayHistoryTest {
    @Test fun keepsTheLatestTimeOfASong() =
        assertEquals(mapOf(1L to 30L, 2L to 20L), mapOf(1L to 10L, 2L to 20L).withPlayed(1, 30))

    @Test fun dropsTheOldestSongs() =
        assertEquals(mapOf(3L to 30L, 2L to 20L), mapOf(1L to 10L, 2L to 20L).withPlayed(3, 30, max = 2))

    @Test fun survivesSaving() {
        val played = mapOf(1L to 1_798_300_000_000L, 1_000_000_123L to 5L)
        assertEquals(played, PlayHistory.fromJson(PlayHistory.toJson(played)))
        assertEquals(emptyMap<Long, Long>(), PlayHistory.fromJson(PlayHistory.toJson(emptyMap())))
    }

    @Test fun skipsBrokenEntries() =
        assertEquals(mapOf(7L to 9L), PlayHistory.fromJson("""{"played":{"7":9,"x":3,"8":"nie","9":0}}"""))
}
