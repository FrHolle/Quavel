package strawberrytag.android.resume

/**
 * Ein auf einem anderen Gerät oder vom Server angefangenes Hörwerk, dessen Dateien auf diesem Gerät fehlen.
 * Die Namen stammen aus den Schlüsseln des Eintrags und sind deshalb kleingeschrieben.
 */
data class MissingWork(
    val record: ResumeRecord,
    val title: String,
    val artist: String,
    /** Album für die Suche nach dem Cover, leer bei Ordnern. */
    val album: String,
    /** Nummer des Kapitels, 0 = unbekannt. */
    val chapter: Int,
) {
    companion object {
        /** `meta:interpret|album|cd|nummer|titel|länge` */
        private val meta = Regex("meta:([^|]*)\\|(.*)\\|(\\d+)\\|(\\d+)\\|(.*)\\|(\\d+)")

        /** Alle Schlüssel, unter denen ein Titel dieses Geräts ein Hörwerk sein kann. */
        fun keysOf(inputs: List<WorkInput>): Set<String> =
            inputs.flatMapTo(HashSet()) { listOf(WorkKey.albumKey(it), WorkKey.songKey(it), WorkKey.metaKey(it)) }.apply { remove("") }

        /** Angefangene Werke, zu denen weder ein Werk in [works] noch ein Titel mit einem Schlüssel aus [localKeys] gehört; neueste zuerst. */
        fun fromRecords(records: List<ResumeRecord>, works: List<WorkInfo>, localKeys: Set<String>, nowMs: Long): List<MissingWork> =
            records.filter { r ->
                !r.isExpired(nowMs) && r.work !in localKeys && r.workAlt !in localKeys && works.none { r.isSameWork(it.work, it.workAlt) }
            }.sortedWith { a, b -> ResumeRecord.compareClock(b.t, a.t) }.mapNotNull(::fromRecord)

        /** null, wenn sich aus den Schlüsseln kein Name ablesen lässt. */
        private fun fromRecord(record: ResumeRecord): MissingWork? {
            val track = listOf(record.track, record.trackAlt).firstNotNullOfOrNull(meta::matchEntire)?.groupValues
            // Bei mehreren CDs zählt die Nummer je CD und sagt nichts über das ganze Werk.
            val chapter = track?.takeIf { (it[3].toIntOrNull() ?: 0) <= 1 }?.get(4)?.toIntOrNull() ?: 0
            for (key in listOf(record.work, record.workAlt)) {
                if (key.startsWith("album:")) {
                    val artist = key.removePrefix("album:").substringBefore('|')
                    val album = key.substringAfter('|', "")
                    if (album.isNotEmpty()) return MissingWork(record, album, artist, album, chapter)
                }
                if (key.startsWith("dir:")) {
                    val folder = key.removePrefix("dir:").trimEnd('/').substringAfterLast('/')
                    if (folder.isNotEmpty()) return MissingWork(record, folder, "", "", chapter)
                }
                meta.matchEntire(key)?.groupValues?.let { m ->
                    // Eine Datei für das ganze Werk, die Nummer ist kein Kapitel.
                    val title = m[5].ifEmpty { m[2] }
                    if (title.isNotEmpty()) return MissingWork(record, title, m[1], m[2], 0)
                }
            }
            // Werk nur mit MusicBrainz-ID: Die Tags des Kapitels nennen das Album.
            return track?.takeIf { it[2].isNotEmpty() }?.let { MissingWork(record, it[2], it[1], it[2], chapter) }
        }
    }
}
