package strawberrytag.android.server.sync

import java.time.Instant
import strawberrytag.android.resume.ResumeRecord
import strawberrytag.android.resume.WorkInfo
import strawberrytag.android.server.ServerBookmark
import strawberrytag.android.server.ServerTrack

/**
 * Kommentar der eigenen Lesezeichen mit der Zeit des Hörens: Der Server kennt nur die Zeit des Speicherns, eine spät
 * gesendete alte Stelle sähe sonst neu aus. Gleiches Format am Desktop: `Quavel 2027-01-02T03:04:05.678Z @123456`.
 */
object BookmarkComment {
    private val pattern = Regex("""^Quavel (\S+) @(\d{1,13})$""")

    fun of(heardMs: Long, positionMs: Long): String = "Quavel ${Instant.ofEpochMilli(heardMs)} @$positionMs"

    fun isOwn(comment: String): Boolean = comment.startsWith("Quavel ")

    /** Zeit des Hörens. Hat ein anderes Programm die Stelle seitdem geändert, gilt die Zeit des Servers. */
    fun heardMs(bookmark: ServerBookmark): Long {
        val match = pattern.find(bookmark.comment)
        val heard = match?.takeIf { it.groupValues[2] == bookmark.positionMs.toString() }?.let { runCatching { Instant.parse(it.groupValues[1]).toEpochMilli() }.getOrNull() }
        return heard ?: bookmark.changedMs
    }
}

/** Was ein Abgleich der Hörpositionen ändert. Rechnet nur, fragt und schreibt nichts. */
class PositionPlan(
    /** Örtlich zu übernehmen. */
    val take: List<ResumeRecord>,
    val put: List<Put>,
    /** Titel, deren eigenes Lesezeichen wegfällt. */
    val delete: List<String>,
) {
    class Put(val record: ResumeRecord, val trackId: String)

    val isEmpty get() = take.isEmpty() && put.isEmpty() && delete.isEmpty()

    private class Mark(val bookmark: ServerBookmark, val info: WorkInfo, val heardMs: Long)

    companion object {
        /** Gerät in der Uhr übernommener Einträge; bei gleicher Zeit gewinnt damit immer der örtliche. */
        const val SERVER_DEVICE = "00000000000000000000000000000000"
        private const val SAME_POSITION_MS = 1_500L

        /**
         * [sent] nennt je Werk die Zeit des zuletzt abgeglichenen Standes. Ist er nicht älter als der örtliche, wurde das
         * Lesezeichen anderswo entfernt: Es wird nicht neu angelegt, und die örtliche Stelle bleibt.
         */
        fun of(
            bookmarks: List<ServerBookmark>, records: List<ResumeRecord>, sent: Map<String, Long>, nowMs: Long,
            resolve: (ServerTrack) -> WorkInfo?, trackId: (ResumeRecord) -> String?,
        ): PositionPlan {
            val marks = bookmarks.mapNotNull { b -> resolve(b.track)?.let { Mark(b, it, heard(BookmarkComment.heardMs(b), it, sent, nowMs)) } }.toMutableList()
            val take = ArrayList<ResumeRecord>()
            val put = ArrayList<Put>()
            val delete = ArrayList<String>()
            val done = ArrayList<ResumeRecord>()
            for (r in records.filter { it.isValid }.sortedWith { a, b -> ResumeRecord.compareClock(b.t, a.t) }) {
                // Dasselbe Werk unter dem anderen Schlüssel, der neuere Eintrag gilt.
                if (done.any { it.isSameWork(r.work, r.workAlt) }) continue
                done += r
                val own = marks.filter { r.isSameWork(it.info.work, it.info.workAlt) }
                marks.removeAll(own)
                val newest = own.maxByOrNull { it.heardMs }
                val heard = ResumeRecord.clockMs(r.t)
                if (newest != null && newest.heardMs > heard) {
                    val same = r.isInProgress && r.isTrack(newest.info.track, newest.info.trackAlt) && kotlin.math.abs(r.posMs - newest.bookmark.positionMs) < SAME_POSITION_MS
                    if (!same) take += taken(newest, r)
                    continue
                }
                if (!r.isInProgress) {
                    delete += own.filter { BookmarkComment.isOwn(it.bookmark.comment) }.map { it.bookmark.track.id }
                    continue
                }
                if (newest != null && newest.heardMs == heard) continue
                if (r.isExpired(nowMs) || heard <= (sent[r.work] ?: 0)) continue
                val id = own.firstOrNull { r.isTrack(it.info.track, it.info.trackAlt) }?.bookmark?.track?.id ?: trackId(r) ?: continue
                put += Put(r, id)
                delete += own.filter { it.bookmark.track.id != id && BookmarkComment.isOwn(it.bookmark.comment) }.map { it.bookmark.track.id }
            }
            while (marks.isNotEmpty()) {
                val first = marks.first().info
                val own = marks.filter { it.info.work == first.work || (first.workAlt.isNotEmpty() && it.info.workAlt == first.workAlt) }
                marks.removeAll(own)
                taken(own.maxBy { it.heardMs }, null).takeIf { !it.isExpired(nowMs) }?.let(take::add)
            }
            return PositionPlan(take, put, delete)
        }

        /** Geht die Uhr des Servers vor, wird die Stelle einmal übernommen, gewinnt aber nicht gegen später hier Gehörtes. */
        private fun heard(heardMs: Long, info: WorkInfo, sent: Map<String, Long>, nowMs: Long): Long =
            if (heardMs <= nowMs) heardMs else minOf(nowMs, sent[info.work] ?: sent[info.workAlt] ?: nowMs)

        private fun taken(mark: Mark, existing: ResumeRecord?): ResumeRecord =
            (existing ?: ResumeRecord(mark.info.work, mark.info.kind, mark.info.track, workAlt = mark.info.workAlt)).copy(
                track = mark.info.track, trackAlt = mark.info.trackAlt, posMs = mark.bookmark.positionMs, trackDurMs = mark.bookmark.track.durationMs,
                state = ResumeRecord.STATE_IN_PROGRESS, t = String.format(java.util.Locale.ROOT, "%013d-0000-%s", mark.heardMs, SERVER_DEVICE),
            )
    }
}
