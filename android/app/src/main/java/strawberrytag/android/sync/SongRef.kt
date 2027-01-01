package strawberrytag.android.sync

import kotlin.math.abs
import strawberrytag.android.resume.WorkInput
import strawberrytag.android.resume.WorkKey

/**
 * Wie eine Datei im Sync-Ordner einen Titel nennt (docs/sync-format-v1.md, „Song reference“): über die Schlüssel aus seinen Tags
 * und das Ende seines Pfads, jeweils der aktuelle zuerst, dann die früheren. So findet ihn auch ein Gerät, das noch die alten Tags
 * oder den alten Dateinamen hat. Gleiche Regeln wie `src/sync/songref.cpp` am Desktop.
 */
data class SongRef(
    val keys: List<String>,
    /** [fileEnd]; nur zum Unterscheiden von Titeln mit gleichen Schlüsseln, nie zum Öffnen einer Datei. */
    val files: List<String> = emptyList(),
    /** Für die Anzeige eines Titels, der auf diesem Gerät fehlt. */
    val title: String = "",
    val artist: String = "",
    val lengthMs: Long = 0,
) {
    /** Hängt Schlüssel und Dateien eines früheren Stands hinter die aktuellen. */
    fun withEarlier(earlierKeys: List<String>, earlierFiles: List<String>) =
        copy(keys = (keys + earlierKeys).distinct(), files = (files + earlierFiles).distinct())

    /** Höchstens [MAX_KEYS] Schlüssel und [MAX_FILES] Dateien; der aktuelle `meta:`-Schlüssel ist immer dabei. */
    fun toMap(): Map<String, Any?> {
        var written = keys.take(MAX_KEYS)
        if (written.none(::isMetaKey)) keys.firstOrNull(::isMetaKey)?.let { written = written.dropLast(1) + it }
        return LinkedHashMap<String, Any?>().apply {
            put("k", written)
            if (files.isNotEmpty()) put("f", files.take(MAX_FILES))
            put("title", title.take(MAX_TEXT_LENGTH))
            put("artist", artist.take(MAX_TEXT_LENGTH))
            put("ms", lengthMs)
        }
    }

    companion object {
        const val MAX_KEYS = 8
        const val MAX_FILES = 8
        const val MAX_TEXT_LENGTH = 4096

        fun isMetaKey(key: String) = key.startsWith("meta:")

        /** null, wenn der Verweis beschädigt ist, zu lange Texte oder keinen `meta:`-Schlüssel hat. */
        fun fromMap(map: Map<*, *>): SongRef? {
            val ref = SongRef(
                keys = readList(map["k"], MAX_KEYS),
                files = readList(map["f"], MAX_FILES),
                title = map["title"] as? String ?: "",
                artist = map["artist"] as? String ?: "",
                lengthMs = ((map["ms"] as? Number)?.toLong() ?: 0).coerceAtLeast(0),
            )
            return ref.takeIf { it.keys.any(::isMetaKey) && it.title.length <= MAX_TEXT_LENGTH && it.artist.length <= MAX_TEXT_LENGTH }
        }

        /** Leer, wenn ein Wert kein Text oder zu lang ist. */
        private fun readList(value: Any?, max: Int): List<String> {
            val list = (value as? List<*> ?: return emptyList())
            val result = LinkedHashSet<String>()
            for (entry in list) {
                if (entry !is String || entry.isEmpty() || entry.length > MAX_TEXT_LENGTH) return emptyList()
                result += entry
                if (result.size == max) break
            }
            return result.toList()
        }

        fun of(input: WorkInput) = SongRef(
            keys = listOf(WorkKey.songKey(input), WorkKey.metaKey(input)).distinct(),
            files = listOf(fileEnd("${input.folder}/${input.fileName}")).filter { it.isNotEmpty() },
            title = input.title,
            artist = input.artist,
            lengthMs = input.durationMs.coerceAtLeast(0),
        )

        /** Die letzten zwei Teile eines Pfads, vereinheitlicht wie die Schlüssel: „album/01 lied.mp3“. */
        fun fileEnd(path: String): String =
            path.split('/').filter { it.isNotEmpty() }.takeLast(2).joinToString("/") { WorkKey.normalizeKeyPart(it) }
    }
}

/** Findet die Titel dieses Geräts zu den Verweisen anderer Geräte. */
class SongRefIndex {
    sealed interface Result {
        /** Alle Titel, die passen, aufsteigend. */
        val candidates: List<Long>
    }
    data class Found(val id: Long, override val candidates: List<Long>) : Result
    data object Missing : Result { override val candidates get() = emptyList<Long>() }
    /** Mehrere passen, oder nur einer, der nicht sicher ist. Dann darf nichts angewendet werden. */
    data class Ambiguous(override val candidates: List<Long>) : Result

    private val songs = HashMap<Long, SongRef>()
    private val byKey = HashMap<String, MutableSet<Long>>()

    fun clear() {
        songs.clear()
        byKey.clear()
    }

    /** Nimmt einen Titel auf oder ersetzt ihn; [ref] hat die aktuellen und früheren Schlüssel. */
    fun set(id: Long, ref: SongRef) {
        remove(id)
        songs[id] = ref
        for (key in ref.keys) byKey.getOrPut(indexKey(key)) { HashSet(2) } += id
    }

    fun remove(id: Long) {
        val ref = songs.remove(id) ?: return
        for (key in ref.keys) {
            val indexKey = indexKey(key)
            val ids = byKey[indexKey] ?: continue
            ids -= id
            if (ids.isEmpty()) byKey -= indexKey
        }
    }

    fun find(ref: SongRef): Result {
        // Die Titel aller Schlüssel zählen, auch der früheren: Wurden auf einem Gerät die Tags zweier Titel vertauscht,
        // passt der aktuelle Schlüssel hier zur falschen der beiden Dateien.
        val certain = HashSet<Long>()
        val uncertain = HashSet<Long>()
        for (key in ref.keys) if (!SongRef.isMetaKey(key)) byKey[indexKey(key)]?.let(certain::addAll)
        if (certain.isEmpty()) {
            for (key in ref.keys) {
                if (!SongRef.isMetaKey(key)) continue
                for (id in byKey[indexKey(key)].orEmpty()) {
                    val lengthMs = songs.getValue(id).lengthMs
                    val known = ref.lengthMs > 0 && lengthMs > 0
                    if (known && abs(ref.lengthMs - lengthMs) > MAX_LENGTH_DIFFERENCE_MS) continue
                    if (known && !isWeakKey(key)) certain += id else uncertain += id
                }
            }
        }
        val all = (certain + uncertain).sorted()
        if (all.isEmpty()) return Missing
        if (all.size == 1 && certain.size == 1) return Found(all[0], all)
        val withFile = all.filter { id -> songs.getValue(id).files.any { it in ref.files } }
        return if (withFile.size == 1) Found(withFile[0], all) else Ambiguous(all)
    }

    companion object {
        /** Geräte lesen die Länge derselben Datei etwas verschieden. */
        const val MAX_LENGTH_DIFFERENCE_MS = 3000L

        /** Ohne die Länge: Sie ist gerundet und kann auf einem anderen Gerät anders sein. */
        private fun indexKey(key: String) = if (SongRef.isMetaKey(key)) key.substringBeforeLast('|') else key

        /** Ohne Interpret und Album passt ein Titel wie „Titel 1“ zu zu vielen. */
        private fun isWeakKey(key: String) = key.startsWith("meta:||")
    }
}
