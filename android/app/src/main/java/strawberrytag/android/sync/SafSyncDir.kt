package strawberrytag.android.sync

import android.content.ContentResolver
import android.net.Uri
import android.provider.DocumentsContract
import android.provider.DocumentsContract.Document
import java.io.FileNotFoundException
import java.io.IOException
import strawberrytag.android.R
import strawberrytag.android.TextIOException

/**
 * Sync-Ordner über das Storage Access Framework: ein mit ACTION_OPEN_DOCUMENT_TREE gewählter Ordner,
 * etwa von Syncthing im gemeinsamen Speicher oder vom Nextcloud-Client.
 */
class SafSyncDir(private val resolver: ContentResolver, private val tree: Uri) : SyncDir {
    private val rootId = DocumentsContract.getTreeDocumentId(tree)

    private class Child(val id: String, val name: String, val isDir: Boolean, val size: Long, val modifiedMs: Long)

    private fun children(parentId: String): List<Child> {
        val uri = DocumentsContract.buildChildDocumentsUriUsingTree(tree, parentId)
        val projection = arrayOf(Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED)
        val cursor = try {
            resolver.query(uri, projection, null, null, null)
        } catch (e: FileNotFoundException) {
            return emptyList()
        } ?: return emptyList()
        return cursor.use {
            buildList {
                while (it.moveToNext()) {
                    val size = if (it.isNull(3)) -1 else it.getLong(3)
                    add(Child(it.getString(0), it.getString(1) ?: "", it.getString(2) == Document.MIME_TYPE_DIR, size, if (it.isNull(4)) 0 else it.getLong(4)))
                }
            }
        }
    }

    /** Dokument-ID zum Pfad oder null; mit [create] werden fehlende Ordner angelegt. */
    private fun resolve(segments: List<String>, create: Boolean): String? {
        var id = rootId
        for (name in segments) {
            val child = children(id).firstOrNull { it.name == name && it.isDir }
            id = when {
                child != null -> child.id
                create -> createDocument(id, Document.MIME_TYPE_DIR, name)
                else -> return null
            }
        }
        return id
    }

    private fun createDocument(parentId: String, mime: String, name: String): String {
        val parent = DocumentsContract.buildDocumentUriUsingTree(tree, parentId)
        val uri = DocumentsContract.createDocument(resolver, parent, mime, name) ?: throw TextIOException(R.string.sync_cannot_create, name)
        val id = DocumentsContract.getDocumentId(uri)
        // Manche Anbieter hängen eine Endung oder „(1)“ an; dann wäre die Datei für die anderen Geräte unsichtbar.
        val actual = children(parentId).firstOrNull { it.id == id }?.name
        if (actual != null && actual != name) {
            DocumentsContract.deleteDocument(resolver, uri)
            throw TextIOException(R.string.sync_created_as, name, actual)
        }
        return id
    }

    private fun split(path: String) = path.split('/').filter { it.isNotEmpty() }

    private fun find(path: String): Child? {
        val segments = split(path)
        val parentId = resolve(segments.dropLast(1), create = false) ?: return null
        return children(parentId).firstOrNull { it.name == segments.last() }
    }

    override fun read(path: String, maxSize: Int): ByteArray? {
        val child = find(path)?.takeIf { !it.isDir } ?: return null
        val uri = DocumentsContract.buildDocumentUriUsingTree(tree, child.id)
        val input = resolver.openInputStream(uri) ?: throw TextIOException(R.string.sync_cannot_open, path)
        return input.use {
            val out = java.io.ByteArrayOutputStream()
            val buffer = ByteArray(64 * 1024)
            while (true) {
                val n = it.read(buffer)
                if (n < 0) break
                out.write(buffer, 0, n)
                if (out.size() > maxSize) throw TextIOException(R.string.sync_too_large, path)
            }
            out.toByteArray()
        }
    }

    override fun write(path: String, data: ByteArray) {
        val segments = split(path)
        val parentId = resolve(segments.dropLast(1), create = true)!!
        val name = segments.last()
        val id = children(parentId).firstOrNull { it.name == name && !it.isDir }?.id
            ?: createDocument(parentId, "application/octet-stream", name)
        val uri = DocumentsContract.buildDocumentUriUsingTree(tree, id)
        // „wt“ kürzt die Datei; ein Ersetzen über Umbenennen bieten nicht alle Anbieter an.
        val output = resolver.openOutputStream(uri, "wt") ?: throw TextIOException(R.string.sync_cannot_write, path)
        output.use { it.write(data) }
    }

    override fun listDirs(path: String): List<String> {
        val id = resolve(split(path), create = false) ?: return emptyList()
        return children(id).filter { it.isDir }.map { it.name }.sorted()
    }

    override fun listFiles(path: String): List<SyncDir.Entry> {
        val id = resolve(split(path), create = false) ?: return emptyList()
        return children(id).filter { !it.isDir }.map { SyncDir.Entry(it.name, it.size, it.modifiedMs) }.sortedBy { it.name }
    }

    override fun exists(path: String) = find(path) != null
}
