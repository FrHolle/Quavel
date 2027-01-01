package strawberrytag.android.sync

import java.security.MessageDigest
import strawberrytag.android.R
import strawberrytag.android.UiText

/**
 * Alle Inhalte außer den Hörpositionen haben denselben Kopf (docs/sync-format-v1.md, „Further device files“).
 * Was sonst im Objekt steht, gehört zum Inhalt. Gleiche Regeln wie `src/sync/syncdocument.cpp` am Desktop.
 */
class SyncDocument(
    /** Dateiname ohne „.json“, etwa `titles-0`. */
    val name: String,
    /** Zum Beispiel `strawberrytag-sync-titles`. */
    val format: String,
    /** Aus [SyncState.reserveSeq], steigt mit jeder Änderung. */
    val seq: Long,
    /** Ohne den Kopf. */
    val content: Map<String, Any?>,
    val version: Long = 1,
    val minReaderVersion: Long = 1,
) {
    enum class WriteResult {
        UNCHANGED,
        WRITTEN,
        /**
         * Im Ordner liegt eine neuere Datei dieses Geräts, als es selbst geschrieben hat: Die App-Daten wurden kopiert oder aus einer
         * Sicherung geholt. Nichts wurde geschrieben, das Gerät braucht eine neue Geräte-ID.
         */
        COPIED,
    }

    class RemoteFile(val deviceId: String, val name: String, val document: SyncDocument?, val error: UiText?)

    fun encode(deviceId: String, app: String): ByteArray {
        val obj = linkedMapOf<String, Any?>(
            "format" to format, "version" to version, "min_reader_version" to minReaderVersion, "device" to deviceId, "app" to app, "seq" to seq,
        )
        obj += content
        return SyncJson.write(obj).toByteArray(Charsets.UTF_8)
    }

    /** Schreibt die Datei des eigenen Geräts, wenn sich ihr Inhalt geändert hat. */
    fun writeOwn(folder: SyncFolder, ownDeviceId: String, identity: ByteArray?, app: String): WriteResult {
        val existing = try {
            folder.readDeviceFile(ownDeviceId, name, identity)?.let { decode(it, ownDeviceId, name, format, version) }
        } catch (e: SyncTooNewException) {
            // Vor dem Zurückgehen auf eine ältere Version geschrieben: bleibt, statt durch weniger ersetzt zu werden.
            throw e
        } catch (e: SyncException) {
            // Was nicht lesbar ist, wird neu geschrieben.
            null
        }
        if (existing != null) {
            if (sameContent(existing.content, content)) return WriteResult.UNCHANGED
            if (existing.seq >= seq) return WriteResult.COPIED
        }
        folder.writeOwnDeviceFile(ownDeviceId, name, encode(ownDeviceId, app), identity)
        return WriteResult.WRITTEN
    }

    companion object {
        private val HEAD = setOf("format", "version", "min_reader_version", "device", "app", "seq")

        /** Wirft [SyncException], wenn die Datei beschädigt, fremd oder zu neu ist. */
        fun decode(data: ByteArray, deviceId: String, name: String, format: String, readerVersion: Long): SyncDocument {
            val obj = SyncJson.parseObject(String(data, Charsets.UTF_8))
            if (obj == null || obj["format"] != format) throw SyncException(R.string.sync_device_file_damaged)
            if (obj["device"] != deviceId) throw SyncException(R.string.sync_device_file_foreign)
            val minReader = (obj["min_reader_version"] as? Number)?.toLong() ?: 1
            if (minReader > readerVersion) throw SyncTooNewException()
            val seq = (obj["seq"] as? Long)?.takeIf { it >= 0 } ?: throw SyncException(R.string.sync_device_file_damaged)
            return SyncDocument(name, format, seq, obj.filterKeys { it !in HEAD }, (obj["version"] as? Number)?.toLong() ?: 1, minReader)
        }

        /** Gleich bei gleichem Inhalt, egal welche `seq` und App-Version. */
        fun contentHash(content: Map<String, Any?>): String =
            MessageDigest.getInstance("SHA-256").digest(SyncJson.write(content).toByteArray(Charsets.UTF_8)).joinToString("") { "%02x".format(it) }

        /** Über den Text, weil gelesene Zahlen andere Typen haben können; die Reihenfolge der Felder zählt nicht. */
        private fun sameContent(a: Map<String, Any?>, b: Map<String, Any?>) = SyncJson.write(sorted(a)) == SyncJson.write(sorted(b))

        private fun sorted(value: Any?): Any? = when (value) {
            is Map<*, *> -> value.entries.sortedBy { it.key.toString() }.associateTo(LinkedHashMap()) { it.key to sorted(it.value) }
            is Collection<*> -> value.map(::sorted)
            else -> value
        }

        /**
         * Liest die Dateien [names] aller anderen Geräte. Unveränderte (nach [stamps]) werden übergangen, [stamps] wird für die lesbaren
         * ergänzt; Fehler erscheinen dadurch bei jedem Lauf wieder. Eine fehlende Datei wird nicht gemeldet: Fehlen ist nie Löschen.
         */
        fun readOthers(
            folder: SyncFolder, ownDeviceId: String, identity: ByteArray?, names: Collection<String>, format: String, readerVersion: Long,
            stamps: MutableMap<String, SyncDir.Entry>? = null,
        ): List<RemoteFile> = folder.otherDevices(ownDeviceId).flatMap { deviceId ->
            val files = folder.deviceFiles(deviceId)
            names.mapNotNull { name ->
                val entry = files[name] ?: return@mapNotNull null
                val key = "$deviceId/$name"
                // Ohne Größe und Zeit, die nicht jeder Anbieter nennt, immer lesen.
                if (stamps != null && entry.size >= 0 && entry.modifiedMs > 0 && stamps[key] == entry) return@mapNotNull null
                try {
                    val data = folder.readDeviceFile(deviceId, name, identity) ?: return@mapNotNull null
                    RemoteFile(deviceId, name, decode(data, deviceId, name, format, readerVersion), null).also { stamps?.put(key, entry) }
                } catch (e: SyncException) {
                    RemoteFile(deviceId, name, null, e.text)
                }
            }
        }
    }
}

/** Die Datei braucht eine neuere Version; nur sie wird übergangen. */
class SyncTooNewException : SyncException(R.string.sync_device_file_too_new)
