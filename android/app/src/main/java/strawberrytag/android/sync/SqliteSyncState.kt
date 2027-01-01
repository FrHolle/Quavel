package strawberrytag.android.sync

import android.content.ContentValues
import android.content.Context
import android.database.sqlite.SQLiteDatabase
import android.database.sqlite.SQLiteOpenHelper

/**
 * [SyncState] in `quavel-sync.db`. Module legen ihre Tabellen mit [ensureSchema] an und verwenden [writableDatabase].
 * Tabellen wie am Desktop (`src/sync/syncstate.cpp`, `syncsongs.cpp`).
 */
class SqliteSyncState(context: Context, name: String? = FILE_NAME) : SQLiteOpenHelper(context, name, null, 1), SyncState {

    override fun onCreate(db: SQLiteDatabase) {
        db.execSQL("CREATE TABLE sync_schema (module TEXT PRIMARY KEY, version INTEGER NOT NULL)")
        db.execSQL("CREATE TABLE sync_values (key TEXT PRIMARY KEY, value TEXT NOT NULL)")
        db.execSQL("CREATE TABLE sync_files (name TEXT PRIMARY KEY, seq INTEGER NOT NULL, hash TEXT NOT NULL)")
        // AUTOINCREMENT: Die Kennung eines gelöschten Titels wird nie wieder vergeben.
        db.execSQL(
            "CREATE TABLE sync_songs (id INTEGER PRIMARY KEY AUTOINCREMENT, uid TEXT NOT NULL UNIQUE, keys TEXT NOT NULL, files TEXT NOT NULL, " +
                "title TEXT NOT NULL, artist TEXT NOT NULL, length_ms INTEGER NOT NULL, collection_id INTEGER NOT NULL, location TEXT NOT NULL)",
        )
    }

    /** Die Version der Datei bleibt 1, Änderungen laufen über [ensureSchema]. */
    override fun onUpgrade(db: SQLiteDatabase, oldVersion: Int, newVersion: Int) = Unit

    /**
     * Bringt die Tabellen eines Moduls auf den neuesten Stand. Jeder Schritt ist eine Liste von SQL-Befehlen; ein veröffentlichter Schritt
     * wird nie geändert, neue kommen dahinter.
     */
    fun ensureSchema(module: String, steps: List<List<String>>) = transaction {
        val db = writableDatabase
        val version = db.rawQuery("SELECT version FROM sync_schema WHERE module = ?", arrayOf(module)).use { if (it.moveToFirst()) it.getInt(0) else 0 }
        check(version <= steps.size) { "$module: neuere Tabellen" }
        if (version < steps.size) {
            steps.drop(version).flatten().forEach(db::execSQL)
            db.execSQL("INSERT OR REPLACE INTO sync_schema (module, version) VALUES (?, ?)", arrayOf<Any>(module, steps.size))
        }
    }

    override fun value(key: String): String? =
        readableDatabase.rawQuery("SELECT value FROM sync_values WHERE key = ?", arrayOf(key)).use { if (it.moveToFirst()) it.getString(0) else null }

    override fun setValue(key: String, value: String) =
        writableDatabase.execSQL("INSERT OR REPLACE INTO sync_values (key, value) VALUES (?, ?)", arrayOf(key, value))

    override fun reserveSeq(name: String, contentHash: String): Long = transaction {
        val db = writableDatabase
        val (seq, hash) = db.rawQuery("SELECT seq, hash FROM sync_files WHERE name = ?", arrayOf(name)).use {
            if (it.moveToFirst()) it.getLong(0) to it.getString(1) else 0L to ""
        }
        if (hash == contentHash) seq
        else (seq + 1).also { db.execSQL("INSERT OR REPLACE INTO sync_files (name, seq, hash) VALUES (?, ?, ?)", arrayOf<Any>(name, it, contentHash)) }
    }

    override fun forgetSeqs() = writableDatabase.execSQL("DELETE FROM sync_files")

    override fun <T> transaction(block: () -> T): T {
        val db = writableDatabase
        db.beginTransaction()
        try {
            return block().also { db.setTransactionSuccessful() }
        } finally {
            db.endTransaction()
        }
    }

    override fun loadSongs(): List<SyncSongs.Entry> =
        readableDatabase.rawQuery("SELECT id, uid, keys, files, title, artist, length_ms, collection_id, location FROM sync_songs", null).use { c ->
            buildList(c.count) {
                while (c.moveToNext()) {
                    val ref = SongRef(toList(c.getString(2)), toList(c.getString(3)), c.getString(4), c.getString(5), c.getLong(6))
                    add(SyncSongs.Entry(c.getLong(0), c.getString(1), ref, c.getLong(7), c.getString(8)))
                }
            }
        }

    private fun values(entry: SyncSongs.Entry) = ContentValues().apply {
        put("uid", entry.uid)
        put("keys", toText(entry.ref.keys))
        put("files", toText(entry.ref.files))
        put("title", entry.ref.title)
        put("artist", entry.ref.artist)
        put("length_ms", entry.ref.lengthMs)
        put("collection_id", entry.collectionId)
        put("location", entry.location)
    }

    override fun insertSong(entry: SyncSongs.Entry): Long = writableDatabase.insertOrThrow("sync_songs", null, values(entry))

    override fun updateSong(entry: SyncSongs.Entry) {
        writableDatabase.update("sync_songs", values(entry), "id = ?", arrayOf(entry.id.toString()))
    }

    companion object {
        const val FILE_NAME = "quavel-sync.db"

        /** Ein Wert je Zeile; vereinheitlichte Schlüssel und Dateinamen haben keine Zeilenumbrüche. */
        private fun toText(list: List<String>) = list.filter { '\n' !in it }.joinToString("\n")
        private fun toList(text: String) = text.split('\n').filter { it.isNotEmpty() }
    }
}
