package strawberrytag.android.sync

/**
 * Nennt keine Änderungszeit, damit die Module jede Datei lesen: In den Tests wird so schnell geschrieben, dass Größe und Zeit einer
 * geänderten Datei gleich bleiben können.
 */
internal class UntimedSyncDir(private val files: SyncDir) : SyncDir by files {
    override fun listFiles(path: String) = files.listFiles(path).map { it.copy(modifiedMs = 0) }
}
