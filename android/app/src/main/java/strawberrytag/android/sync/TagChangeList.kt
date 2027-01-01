package strawberrytag.android.sync

/** Die geänderten Tags eines Titels in der Datei `tags` eines Geräts (docs/sync-tags-format-v1.md). */
data class TagChange(
    /** Nennt den Titel in den Listen und Quittungen; mehrere, wenn Geräte ihn unabhängig benannt haben. */
    val ids: List<String>,
    val song: SongRef,
    val fields: Map<String, TagVersion>,
    /** Nur beim Lesen: Felder, die diese Version nicht kennt. */
    val unsupported: List<String> = emptyList(),
    /** Nur beim Lesen: Felder, die beschädigt sind und deshalb fehlen. */
    val damaged: List<String> = emptyList(),
    val cover: Cover? = null,
) {
    data class Cover(val removed: Boolean, val time: SyncTimestamp)

    companion object {
        const val MAX_IDS = 8
    }
}

/** Was ein Gerät mit den Änderungen der anderen gemacht hat, in seiner Datei `tags-ack`. */
data class TagAck(
    /** Das Gerät, das die Änderung anbietet. */
    val deviceId: String,
    val id: String,
    val fields: Map<String, Field>,
) {
    /** Die Quittung gilt nur für die Fassung mit diesem Stand. */
    data class Field(val stamp: TagStamp, val result: TagAckResult)
}

/** Der Inhalt der beiden Dateien für [SyncDocument]. Gleiche Regeln wie `src/sync/tagchangelist.cpp` am Desktop. */
object TagChangeList {
    const val VERSION = 1L
    const val MAX_RECORDS = 5000
    const val CHANGES_NAME = "tags"
    const val CHANGES_FORMAT = "strawberrytag-sync-tags"
    const val ACKS_NAME = "tags-ack"
    const val ACKS_FORMAT = "strawberrytag-sync-tags-ack"

    /** [skipped] zählt beschädigte Einträge, die fehlen. */
    class Parsed<T>(val records: List<T>, val skipped: Int)

    private val fieldName = Regex("[a-z0-9_]{1,64}")

    fun changesToMap(changes: List<TagChange>): Map<String, Any?> = mapOf("records" to changes.map { change ->
        LinkedHashMap<String, Any?>().apply {
            put("id", change.ids.take(TagChange.MAX_IDS))
            put("song", change.song.toMap())
            put("fields", change.fields.toSortedMap().mapValues { (_, version) ->
                LinkedHashMap<String, Any?>().apply {
                    put("new", version.value)
                    if (version.old.isNotEmpty()) put("old", version.old)
                    put("v", version.stamp.toMap())
                }
            })
            change.cover?.let { put("cover", linkedMapOf("change" to if (it.removed) "removed" else "set", "t" to it.time.toString())) }
        }
    })

    /** [deviceId] ist das Gerät der Datei. null, wenn die Liste abgelehnt wird. */
    fun changesFromMap(content: Map<String, Any?>, deviceId: String): Parsed<TagChange>? {
        val records = content["records"] as? List<*> ?: return null
        if (records.size > MAX_RECORDS) return null
        return parse(records) { readChange(it, deviceId) }
    }

    fun acksToMap(acks: List<TagAck>): Map<String, Any?> = mapOf("records" to acks.filter { it.fields.isNotEmpty() }.map { ack ->
        linkedMapOf("device" to ack.deviceId, "id" to ack.id, "fields" to ack.fields.toSortedMap().mapValues { (_, field) ->
            linkedMapOf("v" to field.stamp.toMap(), "result" to field.result.name.lowercase())
        })
    })

    fun acksFromMap(content: Map<String, Any?>): Parsed<TagAck>? = (content["records"] as? List<*>)?.let { parse(it, ::readAck) }

    private fun <T : Any> parse(records: List<*>, read: (Map<*, *>) -> T?): Parsed<T> {
        val result = records.mapNotNull { (it as? Map<*, *>)?.let(read) }
        return Parsed(result, records.size - result.size)
    }

    /** Eine Kennung hat dieselbe Form wie eine Geräte-ID: 32 kleine Hex-Ziffern. */
    private fun isId(value: Any?) = value is String && SyncClock.isValidDeviceId(value)

    private fun readChange(map: Map<*, *>, deviceId: String): TagChange? {
        val ids = map["id"] as? List<*> ?: return null
        if (ids.isEmpty() || !ids.all(::isId) || ids.distinct().size > TagChange.MAX_IDS) return null
        val song = (map["song"] as? Map<*, *>)?.let(SongRef::fromMap) ?: return null
        val fields = LinkedHashMap<String, TagVersion>()
        val unsupported = ArrayList<String>()
        val damaged = ArrayList<String>()
        for ((key, value) in map["fields"] as? Map<*, *> ?: emptyMap<Any?, Any?>()) {
            val name = key as String
            if (!fieldName.matches(name)) return null
            if (!TagFieldValue.isKnownField(name)) {
                unsupported += name
                continue
            }
            val version = (value as? Map<*, *>)?.let { readVersion(name, it, deviceId) }
            if (version != null) fields[name] = version else damaged += name
        }
        return TagChange(ids.distinct().map { it as String }, song, fields, unsupported.sorted(), damaged.sorted(), readCover(map["cover"], deviceId))
    }

    private fun readVersion(field: String, map: Map<*, *>, deviceId: String): TagVersion? {
        val stamp = TagStamp.fromMap(map["v"])
        // Das Gerät, das die Fassung anbietet, hat mindestens eine Änderung darin gemacht.
        if (stamp.time(deviceId) == null) return null
        val value = readValue(field, map["new"]) ?: return null
        val old = (map["old"] as? List<*>).orEmpty().take(TagFieldState.MAX_OLD).map { readValue(field, it) ?: return null }
        return TagVersion(deviceId, value, old, stamp)
    }

    private fun readValue(field: String, value: Any?): List<String>? {
        val list = value as? List<*> ?: return null
        if (list.size > TagFieldValue.MAX_VALUES || !list.all { it is String }) return null
        return TagFieldValue.normalize(field, list.map { it as String }).takeIf { TagFieldValue.isValid(field, it) }
    }

    private fun readCover(value: Any?, deviceId: String): TagChange.Cover? {
        val map = value as? Map<*, *> ?: return null
        val time = (map["t"] as? String)?.let(SyncTimestamp::parse)?.takeIf { it.device == deviceId } ?: return null
        return when (map["change"]) {
            "set" -> TagChange.Cover(false, time)
            "removed" -> TagChange.Cover(true, time)
            else -> null
        }
    }

    private fun readAck(map: Map<*, *>): TagAck? {
        val deviceId = map["device"]
        val id = map["id"]
        if (!isId(deviceId) || !isId(id)) return null
        val fields = LinkedHashMap<String, TagAck.Field>()
        for ((key, value) in map["fields"] as? Map<*, *> ?: emptyMap<Any?, Any?>()) {
            val name = key as String
            val field = value as? Map<*, *> ?: continue
            val stamp = TagStamp.fromMap(field["v"])
            // Ein unbekanntes Ergebnis ist keine Quittung: Die Änderung bleibt in der Liste.
            val result = TagAckResult.entries.find { it.name.lowercase() == field["result"] } ?: continue
            if (fieldName.matches(name) && !stamp.isEmpty) fields[name] = TagAck.Field(stamp, result)
        }
        return TagAck(deviceId as String, id as String, fields)
    }
}
