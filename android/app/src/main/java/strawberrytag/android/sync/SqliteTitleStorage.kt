package strawberrytag.android.sync

/** [TitleStorage] in der Datenbank von [SqliteSyncState]. */
class SqliteTitleStorage(private val state: SqliteSyncState) : TitleStorage {
    init {
        state.ensureSchema(
            "titles",
            listOf(
                listOf(
                    "CREATE TABLE titles_own (song_id INTEGER PRIMARY KEY, rating REAL, rating_time TEXT NOT NULL, epoch TEXT NOT NULL, " +
                        "base INTEGER NOT NULL, count INTEGER NOT NULL, skip_base INTEGER NOT NULL, skip_count INTEGER NOT NULL, last_played INTEGER NOT NULL)",
                    "CREATE TABLE titles_remote (device TEXT NOT NULL, uid TEXT NOT NULL, record TEXT NOT NULL, PRIMARY KEY (device, uid))",
                ),
            ),
        )
    }

    override fun loadOwn(): Map<Long, TitleStorage.Own> =
        state.readableDatabase.rawQuery("SELECT song_id, rating, rating_time, epoch, base, count, skip_base, skip_count, last_played FROM titles_own", null).use { c ->
            buildMap {
                while (c.moveToNext()) {
                    val rating = SyncTimestamp.parse(c.getString(2))?.let { TitleRating(if (c.isNull(1)) null else c.getDouble(1), it) }
                    put(c.getLong(0), TitleStorage.Own(rating, TitlePlays(SyncTimestamp.parse(c.getString(3)), c.getLong(4), c.getLong(5), c.getLong(6), c.getLong(7), c.getLong(8))))
                }
            }
        }

    override fun saveOwn(id: Long, own: TitleStorage.Own) = state.writableDatabase.execSQL(
        "INSERT OR REPLACE INTO titles_own (song_id, rating, rating_time, epoch, base, count, skip_base, skip_count, last_played) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
        arrayOf<Any?>(
            id, own.rating?.value, own.rating?.time?.toString().orEmpty(), own.plays.epoch?.toString().orEmpty(),
            own.plays.base, own.plays.count, own.plays.skipBase, own.plays.skipCount, own.plays.lastPlayed,
        ),
    )

    override fun loadRemote(): List<TitleStorage.Remote> =
        state.readableDatabase.rawQuery("SELECT device, record FROM titles_remote", null).use { c ->
            buildList {
                while (c.moveToNext()) {
                    val record = SyncJson.parseObject(c.getString(1))?.let(TitleRecord::fromMap) ?: continue
                    add(TitleStorage.Remote(c.getString(0), record))
                }
            }
        }

    override fun saveRemote(remote: TitleStorage.Remote) = state.writableDatabase.execSQL(
        "INSERT OR REPLACE INTO titles_remote (device, uid, record) VALUES (?, ?, ?)",
        arrayOf(remote.deviceId, remote.record.uid, SyncJson.write(remote.record.toMap())),
    )
}
