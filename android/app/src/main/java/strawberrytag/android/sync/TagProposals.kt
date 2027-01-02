package strawberrytag.android.sync

import kotlin.math.abs
import strawberrytag.android.tagging.TagFields
import strawberrytag.android.tagging.TagFormat

/** Geänderte Tags eines Titels, über die hier noch zu entscheiden ist. */
data class TagProposal(
    val match: Match,
    /** Nur bei [Match.CERTAIN]; die Kennung in [SyncSongs] und die ID im MediaStore. */
    val id: Long? = null,
    val collectionId: Long? = null,
    /** Nur bei [Match.UNCERTAIN], Kennungen in [SyncSongs]. */
    val candidates: List<Long> = emptyList(),
    /** Je Gerät. */
    val changes: List<TagChange> = emptyList(),
    val fields: List<Field> = emptyList(),
    /** Felder, die diese Version nicht kennt. */
    val unsupported: List<String> = emptyList(),
    /** Auf einem anderen Gerät geändert; das Bild liegt nicht im Sync-Ordner. */
    val cover: TagChange.Cover? = null,
) {
    enum class Match {
        CERTAIN,
        /** Mehrere Titel passen, oder einer, der nicht sicher ist. */
        UNCERTAIN,
        MISSING,
    }

    data class Field(
        val name: String,
        /** Was jetzt in der Datei steht. */
        val here: List<String>,
        /** [TagDecision.Result.SUCCESSOR] oder [TagDecision.Result.CONFLICT]. */
        val decision: TagDecision,
        /** Ob sich der Wert in dieser Datei speichern lässt. */
        val writable: Boolean,
        /** Nur der Nachfolger eines bekannten Werts, der sonst nichts verdrängt. */
        val preselected: Boolean,
    ) {
        /** Nennt das Feld samt Fassungen, damit eine Auswahl nicht für andere Werte gilt. */
        val key get() = "$name/$here/${decision.versions.map { it.stamp }}"
    }

    /** Ob hier etwas zu entscheiden ist. */
    val isOpen get() = match == Match.UNCERTAIN || match == Match.CERTAIN && (cover != null || fields.any { it.writable })
}

/** Was der Nutzer für ein Feld entschieden hat: der Wert für die Datei, null für „auf diesem Gerät nicht“. */
data class TagChoice(val proposal: TagProposal, val field: TagProposal.Field, val value: List<String>?)

/**
 * Macht aus den Listen der anderen Geräte die Vorschau. Gleiche Regeln wie `src/sync/tagsyncmodule.cpp` am Desktop. Hier wird keine
 * Musikdatei geändert; [read] liest eine, wie [TagSyncFields.of], null, wenn sie nicht lesbar ist oder keine Tags haben kann.
 */
class TagProposer(private val store: TagChangeStore, private val songs: SyncSongs, private val read: (collectionId: Long) -> Map<String, List<String>>?) {
    /** Vom Nutzer gewählte Titel, nach der ersten Kennung der Änderung. */
    private val chosen = HashMap<String, Long>()

    @Synchronized fun choose(change: TagChange, id: Long) {
        chosen[change.ids.first()] = id
    }

    @Synchronized fun build(remote: Map<String, List<TagChange>>): List<TagProposal> {
        val values = HashMap<Long, Map<String, List<String>>?>()
        fun valuesOf(id: Long) = values.getOrPut(id) { songs.entry(id)?.takeIf { it.isPresent }?.let { read(it.collectionId) } }

        val open = ArrayList<TagProposal>()
        val bySong = LinkedHashMap<Long, MutableList<TagChange>>()
        for (change in remote.toSortedMap().values.flatten()) {
            if (!store.isOpen(change)) continue
            val (match, ids) = resolve(change, ::valuesOf)
            if (match == TagProposal.Match.CERTAIN) bySong.getOrPut(ids.single()) { ArrayList() } += change
            else open += TagProposal(match, candidates = ids, changes = listOf(change), unsupported = change.unsupported, cover = change.cover)
        }
        val reopened = store.reopened()
        for (id in reopened.keys) if (songs.entry(id)?.isPresent == true) bySong.getOrPut(id) { ArrayList() }

        val certain = bySong.mapNotNull { (id, changes) -> proposal(id, changes, reopened[id].orEmpty(), valuesOf(id)) }
        return certain + open.sortedBy { it.match }
    }

    private fun proposal(id: Long, changes: List<TagChange>, reopened: Map<String, List<TagVersion>>, values: Map<String, List<String>>?): TagProposal? {
        val versions = LinkedHashMap<String, List<TagVersion>>()
        for (change in changes) for ((field, version) in change.fields) versions[field] = versions[field].orEmpty() + version
        for ((field, list) in reopened) {
            val present = versions[field].orEmpty()
            versions[field] = present + list.filter { version -> present.none { it.stamp == version.stamp && it.value == version.value } }
        }
        val fields = versions.toSortedMap().mapNotNull { (field, list) ->
            val here = values?.get(field)
            val decision = store.decide(id, field, here.orEmpty(), list)
            when {
                decision.result == TagDecision.Result.NOTHING -> null
                decision.result == TagDecision.Result.MERGE && here != null -> {
                    store.merged(id, changes, field, here, decision)
                    null
                }
                else -> {
                    val wanted = decision.versions.map { it.value }.distinct()
                    val writable = values != null && here != null && canWrite(field, wanted, values, versions)
                    // Die Datei hat nur ein Feld für beide Arten von Text: Zeiten würden einen anderen Text verdrängen.
                    val displaces = field == "synced_lyrics" && values?.get("lyrics").orEmpty().isNotEmpty()
                    TagProposal.Field(field, here.orEmpty(), decision, writable, writable && !displaces && decision.result == TagDecision.Result.SUCCESSOR)
                }
            }
        }
        val unsupported = changes.flatMap { it.unsupported }.distinct()
        val cover = changes.mapNotNull { it.cover }.filterNot { store.isCoverSeen(id, it) }.maxByOrNull { it.time }
        if (fields.isEmpty() && unsupported.isEmpty() && cover == null) return null
        return TagProposal(TagProposal.Match.CERTAIN, id, songs.entry(id)?.collectionId, emptyList(), changes, fields, unsupported, cover)
    }

    private fun canWrite(field: String, wanted: List<List<String>>, values: Map<String, List<String>>, versions: Map<String, List<TagVersion>>): Boolean = when (field) {
        // Die Zeiten gehen vor, ein Text ohne sie würde sie löschen.
        "lyrics" -> values["synced_lyrics"].orEmpty().isEmpty() && versions["synced_lyrics"].orEmpty().all { it.value.isEmpty() }
        // Namen, die es auf diesem Gerät nicht geben kann.
        TagFields.FILENAME -> wanted.all { it.size == 1 && TagFormat.sanitizeFilename(it[0]) == it[0] }
        else -> true
    }

    /** Ob der Titel, der für die Änderung schon feststand, noch derselbe ist. */
    private fun isStillSame(id: Long, change: TagChange): Boolean {
        val entry = songs.entry(id)?.takeIf { it.isPresent } ?: return false
        if (change.song.lengthMs > 0 && entry.ref.lengthMs > 0 && abs(change.song.lengthMs - entry.ref.lengthMs) > SongRefIndex.MAX_LENGTH_DIFFERENCE_MS) return false
        return change.song.keys.any { it in entry.ref.keys }
    }

    private fun resolve(change: TagChange, values: (Long) -> Map<String, List<String>>?): Pair<TagProposal.Match, List<Long>> {
        fun certain(id: Long) = TagProposal.Match.CERTAIN to listOf(id)
        chosen[change.ids.first()]?.let { if (songs.entry(it)?.isPresent == true) return certain(it) }
        store.idFor(change)?.let { if (isStillSame(it, change)) return certain(it) }
        val result = songs.find(change.song)
        val candidates = result.candidates
        if (result is SongRefIndex.Found) return certain(result.id)
        if (candidates.isEmpty()) return TagProposal.Match.MISSING to emptyList()
        if (candidates.size > 1) {
            // Pfad und Werte der Dateien dürfen sich nicht widersprechen, wie nach dem Vertauschen zweier Titel eines Albums.
            val withFile = candidates.filter { id -> songs.entry(id)?.ref?.files?.firstOrNull()?.let { it in change.song.files } == true }
            val known = candidates.filter { id ->
                val file = values(id) ?: return@filter false
                val matches = change.fields.filterKeys { it != TagFields.FILENAME }.map { (field, version) -> file[field].orEmpty().let { it == version.value || it in version.old } }
                matches.isNotEmpty() && matches.all { it }
            }
            // Nach dem Vertauschen hat der andere Titel den neuen Wert schon, deshalb gehen die alten Werte vor.
            val withValues = known.filter { id -> change.fields.any { (field, version) -> field != TagFields.FILENAME && values(id)?.get(field).orEmpty() in version.old } }.ifEmpty { known }
            val fitting = if (withFile.isEmpty() || withValues.isEmpty()) withFile + withValues else withFile.filter { it in withValues }
            if (fitting.size == 1) return certain(fitting.single())
        }
        return TagProposal.Match.UNCERTAIN to candidates
    }
}

/** Werte anderer Geräte für die Anzeige: eine Zeile, und was die Richtung der Schrift ändert, ist sichtbar. */
object TagValueText {
    private const val MAX_LENGTH = 200

    fun of(field: String, values: List<String>): String {
        val text = if (field == "position") listOf(values.getOrNull(0).orEmpty(), values.getOrNull(1)?.takeIf { it.isNotEmpty() }?.let { "(CD $it)" }.orEmpty()).filter { it.isNotEmpty() }.joinToString(" ")
        else visible(values.joinToString("; ")).replace('\n', ' ')
        return if (text.length > MAX_LENGTH) text.take(MAX_LENGTH) + "…" else text
    }

    fun visible(text: String) = buildString {
        for (c in text) if (c in '\u202A'..'\u202E' || c in '\u2066'..'\u2069' || c == '\u200E' || c == '\u200F' || c == '\u061C') append("<U+%04X>".format(c.code)) else append(c)
    }
}
