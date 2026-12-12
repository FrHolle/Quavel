package strawberrytag.android.sync

import java.io.File
import java.io.IOException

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

    fun exists(path: String): Boolean
}

/** Ordner im Dateisystem; ersetzt Dateien über eine temporäre Datei. */
class FileSyncDir(private val root: File) : SyncDir {
    private fun file(path: String) = File(root, path)

    override fun read(path: String, maxSize: Int): ByteArray? {
        val f = file(path)
        if (!f.isFile) return null
        if (f.length() > maxSize) throw IOException("$path ist zu groß.")
        return f.readBytes().also { if (it.size > maxSize) throw IOException("$path ist zu groß.") }
    }

    override fun write(path: String, data: ByteArray) {
        val f = file(path)
        val parent = f.parentFile!!
        if (!parent.isDirectory && !parent.mkdirs()) throw IOException("Ordner ${parent.path} lässt sich nicht anlegen.")
        val tmp = File(parent, ".${f.name}.tmp")
        tmp.writeBytes(data)
        if (!tmp.renameTo(f)) {
            tmp.delete()
            throw IOException("$path lässt sich nicht schreiben.")
        }
    }

    override fun listDirs(path: String): List<String> =
        file(path).listFiles()?.filter { it.isDirectory }?.map { it.name }?.sorted() ?: emptyList()

    override fun exists(path: String) = file(path).exists()
}
