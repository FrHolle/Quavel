package strawberrytag.android.sync

import kotlin.math.abs
import kotlin.math.round

/**
 * Bewertungen und Zähler im Sync-Ordner (docs/sync-format-v1.md, „Ratings and play counts“): was ein Gerät über einen Titel sagt, und was
 * aus allen zusammen folgt. Gleiche Regeln wie `src/sync/titlestats.cpp` am Desktop.
 */
object TitleStats {
    const val FORMAT = "strawberrytag-sync-titles"
    const val VERSION = 1L
    const val MAX_COUNT = 1_000_000_000L
    /** Zeit einer Bewertung von vor dem Einschalten; jede andere gewinnt gegen sie. */
    const val OLD_MS = 1L

    /** Nach der ersten Ziffer der Kennung, so ändert ein gehörter Titel nur eine kleine Datei. */
    val fileNames = (0..15).map { "titles-" + it.toString(16) }

    /** null, wenn die Kennung beschädigt ist. */
    fun fileName(uid: String): String? = if (SyncClock.isValidDeviceId(uid)) "titles-${uid[0]}" else null

    fun sameRating(a: Double?, b: Double?) = abs((a ?: 0.0) - (b ?: 0.0)) < 0.0006

    /** Die neueste; von denen aus der Zeit vor dem Einschalten die höchste. */
    fun mergeRatings(ratings: List<TitleRating>): TitleRating? = ratings.reduceOrNull { best, next ->
        when {
            best.isOld && next.isOld && !sameRating(best.value, next.value) -> if ((next.value ?: 0.0) > (best.value ?: 0.0)) next else best
            next.time > best.time -> next
            else -> best
        }
    }

    fun mergePlays(plays: List<TitlePlays>): PlayTotals {
        val epoch = plays.mapNotNull { it.epoch }.maxOrNull()
        val counting = plays.filter { it.epoch == epoch }
        return PlayTotals(
            epoch = epoch,
            plays = (counting.sumOf { it.count } + (counting.maxOfOrNull { it.base } ?: 0)).coerceAtMost(MAX_COUNT),
            skips = (counting.sumOf { it.skipCount } + (counting.maxOfOrNull { it.skipBase } ?: 0)).coerceAtMost(MAX_COUNT),
            lastPlayed = counting.maxOfOrNull { it.lastPlayed } ?: 0,
        )
    }
}

/** [value] 0 bis 1, null = ausdrücklich entfernt. */
data class TitleRating(val value: Double?, val time: SyncTimestamp) {
    val isOld get() = time.ms == TitleStats.OLD_MS
}

/** Was ein Gerät gezählt hat. Es zählen nur die Geräte mit der neuesten [epoch]; Zurücksetzen beginnt eine neue. */
data class TitlePlays(
    /** null ist die erste. */
    val epoch: SyncTimestamp? = null,
    /** Stand vor dem Einschalten; der höchste aller Geräte zählt. Auf dem Handy immer 0. */
    val base: Long = 0,
    /** Seitdem gezählt, steigt nur; die aller Geräte werden addiert. */
    val count: Long = 0,
    val skipBase: Long = 0,
    val skipCount: Long = 0,
    /** In Sekunden, 0 für nie. */
    val lastPlayed: Long = 0,
) {
    val isEmpty get() = base == 0L && count == 0L && skipBase == 0L && skipCount == 0L && lastPlayed == 0L
}

data class PlayTotals(val epoch: SyncTimestamp?, val plays: Long, val skips: Long, val lastPlayed: Long)

/** Eintrag eines Geräts zu einem Titel. */
data class TitleRecord(val uid: String, val song: SongRef, val rating: TitleRating? = null, val plays: TitlePlays? = null) {

    fun toMap(): Map<String, Any?> = LinkedHashMap<String, Any?>().apply {
        put("id", uid)
        put("song", song.toMap())
        rating?.let { put("rating", linkedMapOf("v" to (it.value?.let { v -> round(v * 1000) / 1000 } ?: SyncJson.JSON_NULL), "t" to it.time.toString())) }
        plays?.let {
            put("plays", linkedMapOf(
                "epoch" to it.epoch?.toString().orEmpty(), "base" to it.base, "n" to it.count,
                "skip_base" to it.skipBase, "skips" to it.skipCount, "last" to it.lastPlayed,
            ))
        }
    }

    companion object {
        /** null, wenn der Eintrag beschädigt ist; eine beschädigte Bewertung oder beschädigte Zähler fehlen nur. */
        fun fromMap(map: Map<*, *>): TitleRecord? {
            val uid = (map["id"] as? String)?.takeIf { TitleStats.fileName(it) != null } ?: return null
            val song = (map["song"] as? Map<*, *>)?.let(SongRef::fromMap) ?: return null
            return TitleRecord(uid, song, (map["rating"] as? Map<*, *>)?.let(::readRating), (map["plays"] as? Map<*, *>)?.let(::readPlays))
        }

        private fun readRating(map: Map<*, *>): TitleRating? {
            val time = (map["t"] as? String)?.let(SyncTimestamp::parse) ?: return null
            if ("v" !in map) return null
            val value = map["v"]
            if (value == null || value == SyncJson.JSON_NULL) return TitleRating(null, time)
            val number = (value as? Number)?.toDouble()?.takeIf { it in 0.0..1.0 } ?: return null
            return TitleRating(number.takeIf { it > 0 }, time)
        }

        private fun readPlays(map: Map<*, *>): TitlePlays? {
            fun count(name: String): Long? {
                if (name !in map) return 0
                return (map[name] as? Number)?.toLong()?.takeIf { it >= 0 }?.coerceAtMost(TitleStats.MAX_COUNT)
            }
            val epochText = map["epoch"] as? String ?: ""
            val epoch = SyncTimestamp.parse(epochText)
            if (epochText.isNotEmpty() && epoch == null) return null
            return TitlePlays(
                epoch, count("base") ?: return null, count("n") ?: return null, count("skip_base") ?: return null, count("skips") ?: return null,
                ((map["last"] as? Number)?.toLong() ?: 0).coerceAtLeast(0),
            )
        }
    }
}
