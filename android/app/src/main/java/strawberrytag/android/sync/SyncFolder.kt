package strawberrytag.android.sync

import java.io.IOException
import java.time.Instant
import java.time.temporal.ChronoUnit
import strawberrytag.android.resume.ResumeRecord

/**
 * Der Sync-Ordner `Strawberrytag-Sync` nach docs/sync-format-v1.md: Manifest, Schlüsseldatei, eine Datei je Gerät.
 * Gleiche Regeln wie `src/sync/syncfolder.cpp` am Desktop. Kennt kein Android.
 */
class SyncFolder(private val dir: SyncDir) {

    var encrypted = false
        private set
    /** Öffentlicher X25519-Schlüssel des Ordners, nur bei Verschlüsselung. */
    var recipient: ByteArray? = null
        private set

    class DeviceRecords(val deviceId: String, val records: List<ResumeRecord>, val error: String?)

    private fun deviceFile(id: String) = "$ROOT/devices/$id/" + if (encrypted) "resume.json.age" else "resume.json"

    fun exists(): Boolean = dir.exists(MANIFEST)

    private fun read(path: String): ByteArray? = try {
        dir.read(path, MAX_FILE_SIZE)
    } catch (e: IOException) {
        throw SyncException("$path lässt sich nicht lesen: ${e.message}", e)
    }

    private fun write(path: String, data: ByteArray) = try {
        dir.write(path, data)
    } catch (e: IOException) {
        throw SyncException("$path lässt sich nicht schreiben: ${e.message}", e)
    } catch (e: SecurityException) {
        throw SyncException("Kein Zugriff mehr auf den Sync-Ordner. Bitte den Ordner neu wählen.", e)
    }

    /** Liest das Manifest; wirft [SyncException], wenn der Ordner kaputt oder zu neu ist. */
    fun open() {
        val data = read(MANIFEST) ?: throw SyncException("Der Ordner ist nicht für den Sync eingerichtet.")
        val manifest = SyncJson.parseObject(String(data, Charsets.UTF_8))
        if (manifest == null || manifest["format"] != MANIFEST_FORMAT) throw SyncException("Der Sync-Ordner ist beschädigt: $MANIFEST ist kein Quavel-Manifest.")
        if (((manifest["min_reader_version"] as? Number)?.toLong() ?: 1L) > FORMAT_VERSION) {
            throw SyncException("Der Sync-Ordner wurde mit einer neueren Quavel-Version eingerichtet. Bitte Quavel aktualisieren.")
        }
        when (manifest["encryption"]) {
            ENCRYPTION_NONE -> { encrypted = false; recipient = null }
            ENCRYPTION_AGE -> {
                encrypted = true
                recipient = (manifest["recipient"] as? String)?.let(Age::decodeRecipient)
                    ?: throw SyncException("Der Sync-Ordner ist beschädigt: Der öffentliche Schlüssel in $MANIFEST ist ungültig.")
            }
            else -> throw SyncException("Der Sync-Ordner nutzt eine unbekannte Verschlüsselung.")
        }
    }

    /** Richtet den Ordner ein; mit Passphrase verschlüsselt. Gibt den Schlüssel (Identität) zurück, sonst null. */
    fun create(passphrase: String?, scryptLogN: Int = Age.DEFAULT_SCRYPT_LOG_N): ByteArray? {
        if (exists()) throw SyncException("Der Ordner ist schon für den Sync eingerichtet.")
        val manifest = linkedMapOf<String, Any?>(
            "format" to MANIFEST_FORMAT,
            "version" to FORMAT_VERSION,
            "min_reader_version" to FORMAT_VERSION,
            "created" to Instant.now().truncatedTo(ChronoUnit.SECONDS).toString(),
        )
        var identity: ByteArray? = null
        if (passphrase.isNullOrEmpty()) {
            manifest["encryption"] = ENCRYPTION_NONE
            encrypted = false
            recipient = null
        } else {
            val newIdentity = Age.newIdentity()
            val newRecipient = Age.recipientOf(newIdentity)
            // Die Schlüsseldatei ist eine age-Identitätsdatei, so kann auch das Werkzeug age die Gerätedateien entschlüsseln.
            val keyText = "# Strawberrytag sync key\n${Age.encodeIdentity(newIdentity)}\n"
            write(KEY_FILE, Age.encryptWithPassphrase(keyText.toByteArray(Charsets.ISO_8859_1), passphrase, scryptLogN))
            manifest["encryption"] = ENCRYPTION_AGE
            manifest["recipient"] = Age.encodeRecipient(newRecipient)
            encrypted = true
            recipient = newRecipient
            identity = newIdentity
        }
        write(MANIFEST, (SyncJson.write(manifest) + "\n").toByteArray(Charsets.UTF_8))
        return identity
    }

    /** Entschlüsselt den Schlüssel des Ordners mit der Passphrase. */
    fun unlock(passphrase: String): ByteArray {
        val keyFile = read(KEY_FILE) ?: throw SyncException("Die Schlüsseldatei des Sync-Ordners fehlt.")
        val keyText = String(Age.decryptWithPassphrase(keyFile, passphrase), Charsets.ISO_8859_1)
        for (line in keyText.split('\n')) {
            if (!line.startsWith("AGE-SECRET-KEY-1")) continue
            val identity = Age.decodeIdentity(line) ?: continue
            if (isKeyOfFolder(identity)) return identity
        }
        throw SyncException("Der Schlüssel des Sync-Ordners passt nicht zu seinem öffentlichen Schlüssel.")
    }

    fun isKeyOfFolder(identity: ByteArray?): Boolean {
        val r = recipient ?: return false
        return encrypted && identity != null && identity.size == X25519.KEY_SIZE && Age.recipientOf(identity).contentEquals(r)
    }

    /**
     * Wirft [SyncException], wenn ein Gerät mit Schlüssel einen Ordner vorfindet, der jetzt unverschlüsselt ist: Wer die Dateien im Ordner
     * ändern kann, könnte sonst die Verschlüsselung abschalten, und die Hörpositionen würden lesbar geschrieben.
     */
    fun checkEncryptionKept(identity: ByteArray?) {
        if (!encrypted && identity != null) {
            throw SyncException("Der Sync-Ordner wurde verschlüsselt eingerichtet, ist jetzt aber unverschlüsselt. Es wird nichts abgeglichen; den Sync neu einrichten, wenn das gewollt ist.")
        }
    }

    fun readDevice(deviceId: String, identity: ByteArray?): List<ResumeRecord> {
        var data = read(deviceFile(deviceId)) ?: return emptyList()
        if (encrypted) data = Age.decryptWithIdentity(data, identity ?: throw SyncException("Der Sync-Ordner ist gesperrt."))
        return decodeRecords(data, deviceId)
    }

    /** Die Einträge aller anderen Geräte; Ordner mit anderen Namen (etwa Konfliktkopien) werden übergangen. */
    fun readOtherDevices(ownDeviceId: String, identity: ByteArray?): List<DeviceRecords> =
        dir.listDirs("$ROOT/devices")
            .filter { it != ownDeviceId && SyncClock.isValidDeviceId(it) && dir.exists(deviceFile(it)) }
            .map { id ->
                try {
                    DeviceRecords(id, readDevice(id, identity), null)
                } catch (e: SyncException) {
                    DeviceRecords(id, emptyList(), e.message)
                }
            }

    /** Schreibt die eigenen Einträge (Zeitstempel mit eigener Geräte-ID), nur wenn sie sich geändert haben; true, wenn geschrieben. */
    fun writeOwnDevice(ownDeviceId: String, records: List<ResumeRecord>, identity: ByteArray?, app: String): Boolean {
        if (!SyncClock.isValidDeviceId(ownDeviceId)) throw SyncException("Die Geräte-ID ist ungültig.")
        // Nur für den öffentlichen Schlüssel des eigenen Schlüssels verschlüsseln, auch wenn im Manifest ein anderer steht.
        if (encrypted && !isKeyOfFolder(identity)) throw SyncException("Der Schlüssel dieses Geräts gehört nicht zum Sync-Ordner. Bitte die Passphrase erneut eingeben.")
        val own = records.filter { SyncTimestamp.parse(it.t)?.device == ownDeviceId }
        val plaintext = encodeRecords(ownDeviceId, own, app)
        // Unverändert: nicht schreiben, damit die Sync-Programme die Datei nicht erneut übertragen.
        val existing = try {
            read(deviceFile(ownDeviceId))?.let { if (encrypted) Age.decryptWithIdentity(it, identity ?: return@let null) else it }
        } catch (e: SyncException) {
            null
        }
        if (existing != null && existing.contentEquals(plaintext)) return false
        val data = if (encrypted) Age.encryptToRecipient(plaintext, recipient!!) else plaintext
        write(deviceFile(ownDeviceId), data)
        return true
    }

    companion object {
        const val ROOT = "Strawberrytag-Sync"
        const val MANIFEST = "$ROOT/manifest.json"
        const val KEY_FILE = "$ROOT/keys/group.key.age"
        const val FORMAT_VERSION = 1L
        const val MAX_FILE_SIZE = 8 * 1024 * 1024
        private const val MANIFEST_FORMAT = "strawberrytag-sync"
        private const val RESUME_FORMAT = "strawberrytag-sync-resume"
        private const val ENCRYPTION_NONE = "none"
        private const val ENCRYPTION_AGE = "age"
        private const val MAX_WORK_LENGTH = 4096

        fun encodeRecords(deviceId: String, records: List<ResumeRecord>, app: String): ByteArray {
            val obj = linkedMapOf<String, Any?>(
                "format" to RESUME_FORMAT,
                "version" to FORMAT_VERSION,
                "device" to deviceId,
                "app" to app,
                "records" to records.sortedBy { it.work }.map(::recordToMap),
            )
            return SyncJson.write(obj).toByteArray(Charsets.UTF_8)
        }

        fun decodeRecords(data: ByteArray, deviceId: String): List<ResumeRecord> {
            val obj = SyncJson.parseObject(String(data, Charsets.UTF_8))
            if (obj == null || obj["format"] != RESUME_FORMAT) throw SyncException("Die Datei des Geräts ist beschädigt.")
            if (obj["device"] != deviceId) throw SyncException("Die Datei des Geräts gehört zu einem anderen Gerät.")
            val list = obj["records"] as? List<*> ?: return emptyList()
            return list.mapNotNull { item ->
                @Suppress("UNCHECKED_CAST")
                val record = (item as? Map<String, Any?>)?.let(::recordFromMap) ?: return@mapNotNull null
                // Ein Gerät schreibt nur die Einträge, die es selbst geändert hat.
                if (!record.isValid || record.work.length > MAX_WORK_LENGTH || record.track.length > MAX_WORK_LENGTH) null
                else if (SyncTimestamp.parse(record.t)?.device != deviceId) null
                else record
            }
        }

        private val KNOWN = setOf("work", "kind", "track", "pos_ms", "track_dur_ms", "speed", "state", "pinned", "t", "work_alt", "track_alt")

        /** Gleiche Felder wie `hoerpositionen.json`, unbekannte Felder bleiben erhalten. */
        fun recordToMap(r: ResumeRecord): Map<String, Any?> = LinkedHashMap<String, Any?>().apply {
            putAll(r.extra)
            put("work", r.work); put("kind", r.kind); put("track", r.track)
            put("pos_ms", r.posMs); put("track_dur_ms", r.trackDurMs); put("speed", r.speed)
            put("state", r.state); put("pinned", r.pinned); put("t", r.t)
            if (r.workAlt.isNotEmpty()) put("work_alt", r.workAlt)
            if (r.trackAlt.isNotEmpty()) put("track_alt", r.trackAlt)
        }

        fun recordFromMap(m: Map<String, Any?>): ResumeRecord = ResumeRecord(
            work = m["work"] as? String ?: "",
            kind = m["kind"] as? String ?: "",
            track = m["track"] as? String ?: "",
            posMs = ResumeRecord.safePosition((m["pos_ms"] as? Number)?.toLong() ?: 0),
            trackDurMs = ResumeRecord.safePosition((m["track_dur_ms"] as? Number)?.toLong() ?: 0),
            // Wie ResumeTracker.safeSpeed: ungültige Geschwindigkeiten bringen ExoPlayer zum Absturz.
            speed = (m["speed"] as? Number)?.toDouble()?.takeIf { it.isFinite() }?.coerceIn(0.25, 4.0) ?: 1.0,
            state = m["state"] as? String ?: ResumeRecord.STATE_IN_PROGRESS,
            pinned = m["pinned"] as? Boolean ?: false,
            t = m["t"] as? String ?: "",
            workAlt = (m["work_alt"] as? String).orEmpty().take(MAX_WORK_LENGTH),
            trackAlt = (m["track_alt"] as? String).orEmpty().take(MAX_WORK_LENGTH),
            extra = m.filterKeys { it !in KNOWN },
        )
    }
}
