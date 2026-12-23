package strawberrytag.android.resume

/** Ein Hörwerk der Bibliothek mit seinen Titeln in Reihenfolge; Gegenstück zu `src/resume/spokenworks.cpp`. */
data class SpokenWork<T>(val info: WorkInfo, val title: String, val artist: String, val songs: List<T>, val inputs: List<WorkInput>) {
    val lengthMs: Long = inputs.sumOf { it.durationMs.coerceAtLeast(0) }

    /** Stelle des Eintrags in [songs], -1, wenn das Kapitel fehlt. */
    fun indexOf(record: ResumeRecord): Int = inputs.indexOfFirst { record.isTrack(WorkKey.songKey(it), WorkKey.metaKey(it)) }

    fun status(records: List<ResumeRecord>, nowMs: Long): WorkStatus {
        val record = records.filter { it.isSameWork(info.work, info.workAlt) }.maxWithOrNull { a, b -> ResumeRecord.compareClock(a.t, b.t) }
        val inProgress = record != null && !record.isExpired(nowMs)
        val current = if (inProgress) indexOf(record!!) else -1
        return WorkStatus(
            record = record, inProgress = inProgress, finished = record?.state == ResumeRecord.STATE_FINISHED, current = current,
            positionMs = if (current < 0) 0 else inputs.take(current).sumOf { it.durationMs.coerceAtLeast(0) } + record!!.posMs,
        )
    }

    companion object {
        private val number = Regex("[0-9]+")

        /** Zahlen im Dateinamen nach ihrem Wert sortieren: „Kapitel 2“ vor „Kapitel 10“. */
        private fun sortName(name: String) = number.replace(name.lowercase()) { it.value.trimStart('0').padStart(12, '0') }

        fun <T> fromSongs(songs: List<T>, resolver: WorkResolver, inputOf: (T) -> WorkInput): List<SpokenWork<T>> =
            songs.map { it to inputOf(it) }
                .mapNotNull { (song, input) -> resolver.resolve(input) { emptyList() }?.let { Triple(song, input, it) } }
                .groupBy { it.third.work }
                .map { (_, entries) ->
                    val sorted = entries.sortedWith(compareBy({ it.second.disc }, { it.second.track }, { sortName(it.second.fileName) }))
                    val (_, input, info) = sorted.first()
                    SpokenWork(
                        info = info,
                        title = when {
                            info.single -> input.title.ifBlank { input.fileName }
                            input.album.isBlank() -> input.folder.substringAfterLast('/')
                            else -> input.album
                        },
                        artist = input.albumArtist.ifBlank { input.artist },
                        songs = sorted.map { it.first }, inputs = sorted.map { it.second },
                    )
                }
                .sortedWith(compareBy({ sortName(it.title) }, { it.info.work }))
    }
}

/** Hörstand eines Werks; [current] ist der Index des Kapitels, bei dem es weitergeht, sonst -1. */
data class WorkStatus(val record: ResumeRecord?, val inProgress: Boolean, val finished: Boolean, val current: Int, val positionMs: Long) {
    /** Läuft innerhalb von [EXPIRY_WARNING_MS] ab. */
    fun expiresSoon(nowMs: Long): Boolean {
        val r = record?.takeIf { inProgress && !it.pinned } ?: return false
        val days = ResumeRecord.expiryDays(r.kind)
        return days > 0 && days * ResumeRecord.DAY_MS - (nowMs - ResumeRecord.clockMs(r.t)) < EXPIRY_WARNING_MS
    }

    /** Stelle zum Fortsetzen, je nach Pause etwas vor der gemerkten. */
    fun resumeMs(nowMs: Long): Long =
        record?.let { (it.posMs - ResumeRecord.rewindMs(nowMs - ResumeRecord.clockMs(it.t))).coerceAtLeast(0) } ?: 0

    companion object {
        const val EXPIRY_WARNING_MS = 14 * ResumeRecord.DAY_MS
    }
}
