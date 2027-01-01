package strawberrytag.android.sync

/**
 * Was sich der Sync auf diesem Gerät merken muss. Auf dem Gerät in einer eigenen Datenbank ([SqliteSyncState]), in den Tests im Speicher.
 */
interface SyncState {
    fun value(key: String): String?
    fun setValue(key: String, value: String)

    /**
     * Die `seq` für diesen Inhalt der eigenen Datei [name]: eine neue, wenn er sich geändert hat, sonst die letzte. Sie ist gespeichert,
     * bevor die Datei geschrieben wird; so hat der Ordner nach einem Absturz dazwischen nie eine höhere, als dieses Gerät kennt.
     */
    fun reserveSeq(name: String, contentHash: String): Long

    /** Für eine neue Geräte-ID, die noch keine Dateien hat. */
    fun forgetSeqs()

    /** Alles in [block] ganz oder gar nicht, und viel schneller als einzeln. */
    fun <T> transaction(block: () -> T): T

    fun loadSongs(): List<SyncSongs.Entry>
    /** Gibt die neue Kennung zurück, die nie wieder vergeben wird. */
    fun insertSong(entry: SyncSongs.Entry): Long
    fun updateSong(entry: SyncSongs.Entry)
}
