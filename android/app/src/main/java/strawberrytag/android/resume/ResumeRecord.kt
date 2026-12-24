package strawberrytag.android.resume

/**
 * Lesezeichen eines Hörwerks (Hörbuch, Hörspiel, Podcast-Folge).
 * Felder und JSON-Namen wie in `releases/KONZEPT-hoerpositionen.md`, Abschnitt 5, gleich für Desktop und Android.
 */
data class ResumeRecord(
    val work: String,
    val kind: String,
    val track: String,
    val posMs: Long = 0,
    val trackDurMs: Long = 0,
    val speed: Double = 1.0,
    val state: String = STATE_IN_PROGRESS,
    val pinned: Boolean = false,
    /** Hybrid Logical Clock `<ms>-<zähler>-<gerät>`, entscheidet „letzte Änderung gewinnt“. */
    val t: String = "",
    /** Schlüssel aus den Tags, wenn [work] bzw. [track] aus MusicBrainz-IDs stammen, für Geräte, die diese nicht lesen. */
    val workAlt: String = "",
    val trackAlt: String = "",
    /** Felder neuerer Versionen, unverändert aufbewahrt und wieder geschrieben. */
    val extra: Map<String, Any?> = emptyMap(),
) {
    val isValid: Boolean get() = work.isNotEmpty() && t.isNotEmpty()
    val isInProgress: Boolean get() = state == STATE_IN_PROGRESS

    /** Dasselbe Werk, auch wenn ein Gerät den Schlüssel aus den Tags und das andere aus der MusicBrainz-ID gebildet hat. */
    fun isSameWork(otherWork: String, otherAlt: String) = sameKey(work, workAlt, otherWork, otherAlt)

    /**
     * Derselbe Titel. Es genügt das gleiche Kapitel, wenn nur der Titelname abweicht: Ältere Stände der App
     * hatten ihn vom MediaStore, der manche Sonderzeichen falsch liest.
     */
    fun isTrack(otherTrack: String, otherAlt: String) = sameKey(track, trackAlt, otherTrack, otherAlt) ||
        listOf(track, trackAlt).mapNotNull(WorkKey::chapterOf).any { it == WorkKey.chapterOf(otherTrack) || it == WorkKey.chapterOf(otherAlt) }

    /** Nicht mehr in „Weiterhören“: fertig, zurückgesetzt, entfernt sofort; angeheftete laufen nie ab. */
    fun isExpired(nowMs: Long): Boolean {
        if (!isInProgress) return true
        if (pinned || expiryDays(kind) == 0) return false
        return nowMs - clockMs(t) > expiryDays(kind) * DAY_MS
    }

    /** Darf aus dem Speicher fallen: Frist plus Kulanz, damit ein Gerät mit falscher Uhr nichts zu früh verliert. */
    fun isDroppable(nowMs: Long, graceDays: Int): Boolean {
        val age = nowMs - clockMs(t)
        if (!isInProgress) return age > graceDays * DAY_MS
        if (pinned || expiryDays(kind) == 0) return false
        return age > (expiryDays(kind) + graceDays) * DAY_MS
    }

    companion object {
        const val KIND_AUDIOBOOK = "audiobook"
        const val KIND_DRAMA = "drama"
        const val KIND_PODCAST = "podcast"

        const val STATE_IN_PROGRESS = "in_progress"
        const val STATE_FINISHED = "finished"
        const val STATE_CLEARED = "cleared"
        const val STATE_REMOVED = "removed"

        const val DAY_MS = 24L * 60 * 60 * 1000

        /** Obergrenze für Positionen und Längen, wie `kMaxPositionMs` am Desktop. */
        const val MAX_POSITION_MS = 1_000_000_000_000L

        /** Zwei verschiedene Schlüssel aus IDs bleiben verschieden, auch bei gleichen Tags (zwei Ausgaben eines Albums). */
        private fun sameKey(key: String, alt: String, otherKey: String, otherAlt: String) =
            key.isNotEmpty() && otherKey.isNotEmpty() && (key == otherKey || key == otherAlt || alt == otherKey)

        fun safePosition(ms: Long): Long = ms.coerceIn(0, MAX_POSITION_MS)

        /** Fristen dieses Geräts je Art; 0 = nie, ohne Eintrag gilt [defaultExpiryDays]. */
        @Volatile var expiryDaysByKind: Map<String, Int> = emptyMap()

        fun expiryDays(kind: String): Int = expiryDaysByKind[kind]?.coerceAtLeast(0) ?: defaultExpiryDays(kind)

        fun defaultExpiryDays(kind: String): Int = when (kind) {
            KIND_PODCAST -> 90
            KIND_DRAMA -> 180
            else -> 365
        }

        private data class Clock(val ms: Long, val counter: Long, val device: String)

        private fun parse(t: String): Clock {
            val fields = t.split('-')
            if (fields.size < 3) return Clock(0, 0, "")
            return Clock(fields[0].toLongOrNull() ?: 0, fields[1].toLongOrNull() ?: 0, fields.drop(2).joinToString("-"))
        }

        fun clockMs(t: String): Long = parse(t).ms

        /** Negativ, wenn a älter ist als b; Gleichstand entscheidet die größere Geräte-ID. */
        fun compareClock(a: String, b: String): Int {
            val pa = parse(a)
            val pb = parse(b)
            if (pa.ms != pb.ms) return pa.ms.compareTo(pb.ms)
            if (pa.counter != pb.counter) return pa.counter.compareTo(pb.counter)
            return pa.device.compareTo(pb.device)
        }

        /** Sekunden zum Zurückspulen beim Fortsetzen, je nach Pausenlänge (Abschnitt 6.2). */
        fun rewindMs(pausedMs: Long): Long = when {
            pausedMs < 60_000L -> 3_000L
            pausedMs < 60L * 60 * 1000 -> 10_000L
            else -> 30_000L
        }
    }
}
