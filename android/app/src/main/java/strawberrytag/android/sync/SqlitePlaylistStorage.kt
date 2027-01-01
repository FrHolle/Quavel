package strawberrytag.android.sync

/** [PlaylistStorage] in der Datenbank von [SqliteSyncState]. */
class SqlitePlaylistStorage(private val state: SqliteSyncState) : PlaylistStorage {
    init {
        state.ensureSchema(
            "playlists",
            listOf(
                listOf(
                    "CREATE TABLE playlists_registers (device TEXT NOT NULL, list TEXT NOT NULL, item TEXT NOT NULL, gone INTEGER NOT NULL, " +
                        "register TEXT NOT NULL, PRIMARY KEY (device, list, item)) WITHOUT ROWID",
                    "CREATE TABLE playlists_local (list TEXT PRIMARY KEY, playlist TEXT NOT NULL, name TEXT NOT NULL, hidden INTEGER NOT NULL, shown TEXT NOT NULL)",
                ),
            ),
        )
    }

    override fun loadRows(): List<PlaylistStorage.Row> =
        state.readableDatabase.rawQuery("SELECT device, item, gone, register FROM playlists_registers", null).use { c ->
            buildList {
                while (c.moveToNext()) {
                    val register = SyncJson.parseObject(c.getString(3))?.let { PlaylistRegister.fromMap(it, head = c.getString(1).isEmpty()) } ?: continue
                    add(PlaylistStorage.Row(c.getString(0), register, c.getLong(2)))
                }
            }
        }

    override fun loadLocals(): Map<String, PlaylistStorage.Local> =
        state.readableDatabase.rawQuery("SELECT list, playlist, name, hidden, shown FROM playlists_local", null).use { c ->
            buildMap {
                while (c.moveToNext()) {
                    put(c.getString(0), PlaylistStorage.Local(c.getString(1), c.getString(2), c.getInt(3) != 0, c.getString(4).split(' ').filter { it.isNotEmpty() }))
                }
            }
        }

    override fun saveRow(row: PlaylistStorage.Row) = state.writableDatabase.execSQL(
        "INSERT OR REPLACE INTO playlists_registers (device, list, item, gone, register) VALUES (?, ?, ?, ?, ?)",
        arrayOf<Any>(row.device, row.register.list, row.register.item, row.goneMs, SyncJson.write(row.register.toMap())),
    )

    override fun removeRow(device: String, list: String, item: String) =
        state.writableDatabase.execSQL("DELETE FROM playlists_registers WHERE device = ? AND list = ? AND item = ?", arrayOf(device, list, item))

    override fun saveLocal(list: String, local: PlaylistStorage.Local) = state.writableDatabase.execSQL(
        "INSERT OR REPLACE INTO playlists_local (list, playlist, name, hidden, shown) VALUES (?, ?, ?, ?, ?)",
        arrayOf<Any>(list, local.playlist, local.name, if (local.hidden) 1 else 0, local.shown.joinToString(" ")),
    )

    override fun removeLocal(list: String) = state.writableDatabase.execSQL("DELETE FROM playlists_local WHERE list = ?", arrayOf(list))
}
