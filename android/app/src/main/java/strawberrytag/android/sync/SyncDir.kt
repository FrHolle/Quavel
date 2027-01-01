package strawberrytag.android.sync

import java.io.File
import java.io.IOException
import strawberrytag.android.R
import strawberrytag.android.TextIOException

/**
 * Zugriff auf den Sync-Ordner, Pfade relativ zu ihm mit „/“ getrennt.
 * Auf dem Gerät über das Storage Access Framework ([SafSyncDir]), in den Tests über [FileSyncDir].
 */
interface SyncDir {
    /** Inhalt der Datei oder null, wenn es sie nicht gibt; [IOException] bei Lesefehlern und Dateien über [maxSize]. */
    fun read(path: String, maxSize: Int): ByteArray?

    /** Legt fehlende Ordner an und ersetzt die Datei. */
    fun write(path: String, data: ByteArray)

    /** Namen der Unterordner, leer, wenn es den Ordner nicht gibt. */
    fun listDirs(path: String): List<String>

    /** Dateien eines Ordners, leer, wenn es ihn nicht gibt. */
    fun listFiles(path: String): List<Entry>

    fun exists(path: String): Boolean

    /** [size] -1 und [modifiedMs] 0, wenn der Anbieter sie nicht nennt. */
    data class Entry(val name: String, val size: Long, val modifiedMs: Long)
}

/** Ordner im Dateisystem; ersetzt Dateien über eine temporäre Datei. */
class FileSyncDir(private val root: File) : SyncDir {
    private fun file(path: String) = File(root, path)

    override fun read(path: String, maxSize: Int): ByteArray? {
        val f = file(path)
        if (!f.isFile) return null
        if (f.length() > maxSize) throw TextIOException(R.string.sync_too_large, path)
        return f.readBytes().also { if (it.size > maxSize) throw TextIOException(R.string.sync_too_large, path) }
    }

    override fun write(path: String, data: ByteArray) {
        val f = file(path)
        val parent = f.parentFile!!
        if (!parent.isDirectory && !parent.mkdirs()) throw TextIOException(R.string.sync_cannot_create, parent.path)
        val tmp = File(parent, ".${f.name}.tmp")
        tmp.writeBytes(data)
        if (!tmp.renameTo(f)) {
            tmp.delete()
            throw TextIOException(R.string.sync_cannot_write, path)
        }
    }

    override fun listDirs(path: String): List<String> =
        file(path).listFiles()?.filter { it.isDirectory }?.map { it.name }?.sorted() ?: emptyList()

    override fun listFiles(path: String): List<SyncDir.Entry> =
        file(path).listFiles()?.filter { it.isFile }?.map { SyncDir.Entry(it.name, it.length(), it.lastModified()) }?.sortedBy { it.name } ?: emptyList()

    override fun exists(path: String) = file(path).exists()
}
