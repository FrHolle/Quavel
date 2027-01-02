package strawberrytag.android.server.sync

import java.security.MessageDigest

/** Ausschnitt der Warteschlange für den Server: nur dessen Titel, höchstens [MAX] rund um den laufenden. */
class QueueSnapshot(val ids: List<String>, val index: Int, val positionMs: Long, val timeMs: Long, /** Titel vom Gerät und Sender, die fehlen. */ val skipped: Int) {
    val signature: String get() = signature(ids, ids[index], positionMs)

    companion object {
        const val MAX = 500

        /** [ids] mit null für alles, was nicht vom Server ist; null, wenn gerade nichts vom Server läuft. */
        fun of(ids: List<String?>, current: Int, positionMs: Long, timeMs: Long): QueueSnapshot? {
            if (ids.getOrNull(current) == null) return null
            val index = (0 until current).count { ids[it] != null }
            val known = ids.filterNotNull()
            val from = (index - MAX / 2).coerceIn(0, (known.size - MAX).coerceAtLeast(0))
            return QueueSnapshot(known.subList(from, minOf(from + MAX, known.size)).toList(), index - from, positionMs.coerceAtLeast(0), timeMs, ids.size - known.size)
        }

        /** Erkennt die zuletzt selbst gesendete Fassung wieder; der Programmname allein unterscheidet zwei Geräte nicht. */
        fun signature(ids: List<String>, currentId: String, positionMs: Long): String =
            MessageDigest.getInstance("SHA-256").digest((ids + currentId + (positionMs / 1000).toString()).joinToString("\n").toByteArray())
                .take(12).joinToString("") { "%02x".format(it) }
    }
}
