package strawberrytag.android.data

import java.io.DataInputStream
import java.io.DataOutputStream
import java.io.File
import java.io.IOException

/**
 * Merkt sich die aus den Dateien gelesenen Tags, damit nur neue und geänderte Dateien gelesen werden.
 * Der [Entry.stamp] beschreibt den Stand der Datei; passt er nicht mehr, wird sie neu gelesen.
 */
class TagCache(private val file: File) {
    class Entry(val stamp: String, val tags: Map<String, String>)

    fun load(): Map<Long, Entry> = try {
        DataInputStream(file.inputStream().buffered()).use { input ->
            if (input.readInt() != VERSION) return emptyMap()
            val result = HashMap<Long, Entry>()
            repeat(input.readInt()) {
                val id = input.readLong()
                val stamp = input.readUTF()
                val tags = HashMap<String, String>()
                repeat(input.readInt()) { tags[input.readUTF()] = input.readUTF() }
                result[id] = Entry(stamp, tags)
            }
            result
        }
    } catch (_: IOException) {
        // Fehlt oder ist beschädigt: Dann werden alle Dateien neu gelesen.
        emptyMap()
    }

    fun save(entries: Map<Long, Entry>) {
        val temp = File(file.path + ".tmp")
        try {
            DataOutputStream(temp.outputStream().buffered()).use { out ->
                out.writeInt(VERSION)
                out.writeInt(entries.size)
                for ((id, entry) in entries) {
                    out.writeLong(id)
                    out.writeUTF(entry.stamp)
                    out.writeInt(entry.tags.size)
                    for ((field, value) in entry.tags) { out.writeUTF(field); out.writeUTF(value) }
                }
            }
            if (!temp.renameTo(file)) temp.delete()
        } catch (_: IOException) {
            temp.delete()
        }
    }

    private companion object {
        /** Erhöhen, wenn sich ändert, was gelesen wird. */
        const val VERSION = 2
    }
}
