package strawberrytag.android.sync

/** [TagChangeStorage] in der Datenbank von [SqliteSyncState]. Listen und Stände stehen als JSON darin, gesucht wird nur nach dem Titel. */
class SqliteTagChangeStorage(private val state: SqliteSyncState) : TagChangeStorage {
    init {
        state.ensureSchema(
            "tags",
            listOf(
                listOf(
                    "CREATE TABLE tags_fields (song_id INTEGER NOT NULL, field TEXT NOT NULL, state TEXT NOT NULL, PRIMARY KEY (song_id, field))",
                    "CREATE TABLE tags_songs (song_id INTEGER PRIMARY KEY, info TEXT NOT NULL)",
                ),
            ),
        )
    }

    override fun loadFields(): Map<Long, Map<String, TagFieldState>> =
        state.readableDatabase.rawQuery("SELECT song_id, field, state FROM tags_fields", null).use { c ->
            val result = HashMap<Long, HashMap<String, TagFieldState>>()
            while (c.moveToNext()) TagChangeJson.stateFromText(c.getString(2))?.let { result.getOrPut(c.getLong(0)) { HashMap() }[c.getString(1)] = it }
            result
        }

    override fun saveField(id: Long, field: String, state: TagFieldState) = this.state.writableDatabase.execSQL(
        "INSERT OR REPLACE INTO tags_fields (song_id, field, state) VALUES (?, ?, ?)", arrayOf<Any>(id, field, TagChangeJson.toText(state)),
    )

    override fun loadSongs(): Map<Long, TagChangeStorage.SongInfo> =
        state.readableDatabase.rawQuery("SELECT song_id, info FROM tags_songs", null).use { c ->
            buildMap { while (c.moveToNext()) TagChangeJson.infoFromText(c.getString(1))?.let { put(c.getLong(0), it) } }
        }

    override fun saveSong(id: Long, info: TagChangeStorage.SongInfo) =
        state.writableDatabase.execSQL("INSERT OR REPLACE INTO tags_songs (song_id, info) VALUES (?, ?)", arrayOf<Any>(id, TagChangeJson.toText(info)))
}

/** Die örtliche Form der Zeilen, ohne Android, damit sie auf der JVM testbar ist. */
object TagChangeJson {
    fun toText(state: TagFieldState): String = SyncJson.write(
        linkedMapOf(
            "known" to state.known, "old" to state.old, "v" to state.stamp.toMap(), "declined" to state.declined.map { it.toMap() }, "own" to state.own,
        ),
    )

    fun stateFromText(text: String): TagFieldState? = SyncJson.parseObject(text)?.let { map ->
        TagFieldState(strings(map["known"]), list(map["old"]).map(::strings), TagStamp.fromMap(map["v"]), list(map["declined"]).map(TagStamp::fromMap), map["own"] == true)
    }

    fun toText(info: TagChangeStorage.SongInfo): String = SyncJson.write(
        linkedMapOf(
            "ids" to info.ids, "k" to info.keys, "f" to info.files, "cover" to info.cover?.time?.toString().orEmpty(), "cover_removed" to (info.cover?.removed == true),
            "cover_seen" to info.coverSeen.toMap(),
            "reopened" to info.reopened.mapValues { (_, versions) -> versions.map { linkedMapOf("device" to it.deviceId, "new" to it.value, "old" to it.old, "v" to it.stamp.toMap()) } },
        ),
    )

    fun infoFromText(text: String): TagChangeStorage.SongInfo? = SyncJson.parseObject(text)?.let { map ->
        val cover = (map["cover"] as? String)?.let(SyncTimestamp::parse)?.let { TagChange.Cover(map["cover_removed"] == true, it) }
        val reopened = (map["reopened"] as? Map<*, *>).orEmpty().entries.associate { (field, versions) ->
            field.toString() to list(versions).filterIsInstance<Map<*, *>>().map { TagVersion(it["device"] as? String ?: "", strings(it["new"]), list(it["old"]).map(::strings), TagStamp.fromMap(it["v"])) }.filterNot { it.stamp.isEmpty }
        }.filterValues { it.isNotEmpty() }
        TagChangeStorage.SongInfo(strings(map["ids"]), strings(map["k"]), strings(map["f"]), cover, TagStamp.fromMap(map["cover_seen"]), reopened)
    }

    private fun list(value: Any?) = value as? List<*> ?: emptyList<Any?>()
    private fun strings(value: Any?) = list(value).filterIsInstance<String>()
}
