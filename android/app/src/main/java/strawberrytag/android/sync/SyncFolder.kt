package strawberrytag.android.sync

import java.io.IOException
import java.time.Instant
import java.time.temporal.ChronoUnit
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.resume.ResumeRecord
import strawberrytag.android.uiText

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

    class DeviceRecords(val deviceId: String, val records: List<ResumeRecord>, val error: UiText?)

    private val extension get() = if (encrypted) ".json.age" else ".json"

    private fun deviceFile(id: String, name: String) = "$ROOT/devices/$id/$name$extension"

    fun exists(): Boolean = dir.exists(MANIFEST)

    private fun read(path: String): ByteArray? = try {
        dir.read(path, MAX_FILE_SIZE)
    } catch (e: IOException) {
        throw SyncException(R.string.sync_read_failed, path, e.uiText())
    }

    private fun write(path: String, data: ByteArray) = try {
        dir.write(path, data)
    } catch (e: IOException) {
        throw SyncException(R.string.sync_write_failed, path, e.uiText())
    } catch (e: SecurityException) {
        throw SyncException(R.string.sync_no_access)
    }

    /** Liest das Manifest; wirft [SyncException], wenn der Ordner kaputt oder zu neu ist. */
    fun open() {
        val data = read(MANIFEST) ?: throw SyncException(R.string.sync_not_set_up)
        val manifest = SyncJson.parseObject(String(data, Charsets.UTF_8))
        if (manifest == null || manifest["format"] != MANIFEST_FORMAT) throw SyncException(R.string.sync_bad_manifest, MANIFEST)
        if (((manifest["min_reader_version"] as? Number)?.toLong() ?: 1L) > FORMAT_VERSION) {
            throw SyncException(R.string.sync_too_new)
        }
        when (manifest["encryption"]) {
            ENCRYPTION_NONE -> { encrypted = false; recipient = null }
            ENCRYPTION_AGE -> {
                encrypted = true
                recipient = (manifest["recipient"] as? String)?.let(Age::decodeRecipient)
                    ?: throw SyncException(R.string.sync_bad_public_key, MANIFEST)
            }
            else -> throw SyncException(R.string.sync_unknown_encryption)
        }
    }

    /** Richtet den Ordner ein; mit Passphrase verschlüsselt. Gibt den Schlüssel (Identität) zurück, sonst null. */
    fun create(passphrase: String?, scryptLogN: Int = Age.DEFAULT_SCRYPT_LOG_N): ByteArray? {
        if (exists()) throw SyncException(R.string.sync_already_set_up)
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
        val keyFile = read(KEY_FILE) ?: throw SyncException(R.string.sync_key_file_missing)
        val keyText = String(Age.decryptWithPassphrase(keyFile, passphrase), Charsets.ISO_8859_1)
        for (line in keyText.split('\n')) {
            if (!line.startsWith("AGE-SECRET-KEY-1")) continue
            val identity = Age.decodeIdentity(line) ?: continue
            if (isKeyOfFolder(identity)) return identity
        }
        throw SyncException(R.string.sync_key_mismatch)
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
            throw SyncException(R.string.sync_encryption_removed)
        }
    }

    /** Alle Geräte mit einem Ordner, ohne das eigene; Ordner mit anderen Namen (etwa Konfliktkopien) werden übergangen. */
    fun otherDevices(ownDeviceId: String): List<String> =
        dir.listDirs("$ROOT/devices").filter { it != ownDeviceId && SyncClock.isValidDeviceId(it) }

    /** Die Dateien eines Geräts, Namen ohne „.json“ und „.age“. */
    fun deviceFiles(deviceId: String): Map<String, SyncDir.Entry> =
        dir.listFiles("$ROOT/devices/$deviceId").filter { it.name.endsWith(extension) }.associateBy { it.name.removeSuffix(extension) }

    /** Entschlüsselter Inhalt oder null, wenn es die Datei nicht gibt. */
    fun readDeviceFile(deviceId: String, name: String, identity: ByteArray?): ByteArray? {
        val data = read(deviceFile(deviceId, name)) ?: return null
        return if (encrypted) Age.decryptWithProof(data, identity ?: throw SyncException(R.string.sync_locked)) else data
    }

    fun writeOwnDeviceFile(ownDeviceId: String, name: String, plaintext: ByteArray, identity: ByteArray?) {
        checkOwnDevice(ownDeviceId, identity)
        require(isValidFileName(name)) { name }
        val data = if (encrypted) Age.encryptWithProof(plaintext, identity!!) else plaintext
        // Die anderen Geräte würden sie ablehnen.
        if (data.size > MAX_FILE_SIZE) throw SyncException(R.string.sync_too_large, name)
        write(deviceFile(ownDeviceId, name), data)
    }

    private fun checkOwnDevice(ownDeviceId: String, identity: ByteArray?) {
        if (!SyncClock.isValidDeviceId(ownDeviceId)) throw SyncException(R.string.sync_bad_device_id)
        // Nur für den öffentlichen Schlüssel des eigenen Schlüssels verschlüsseln, auch wenn im Manifest ein anderer steht.
        if (encrypted && !isKeyOfFolder(identity)) throw SyncException(R.string.sync_wrong_device_key)
    }

    fun readDevice(deviceId: String, identity: ByteArray?): List<ResumeRecord> =
        readDeviceFile(deviceId, RESUME, identity)?.let { decodeRecords(it, deviceId) }.orEmpty()

    /** Die Hörpositionen aller anderen Geräte. */
    fun readOtherDevices(ownDeviceId: String, identity: ByteArray?): List<DeviceRecords> =
        otherDevices(ownDeviceId).filter { dir.exists(deviceFile(it, RESUME)) }.map { id ->
            try {
                DeviceRecords(id, readDevice(id, identity), null)
            } catch (e: SyncException) {
                DeviceRecords(id, emptyList(), e.text)
            }
        }

    /** Schreibt die eigenen Einträge (Zeitstempel mit eigener Geräte-ID), nur wenn sie sich geändert haben; true, wenn geschrieben. */
    fun writeOwnDevice(ownDeviceId: String, records: List<ResumeRecord>, identity: ByteArray?, app: String): Boolean {
        checkOwnDevice(ownDeviceId, identity)
        val own = records.filter { SyncTimestamp.parse(it.t)?.device == ownDeviceId }
        val plaintext = encodeRecords(ownDeviceId, own, app)
        // Unverändert: nicht schreiben, damit die Sync-Programme die Datei nicht erneut übertragen.
        val existing = try {
            readDeviceFile(ownDeviceId, RESUME, identity)
        } catch (e: SyncException) {
            null
        }
        if (existing != null && existing.contentEquals(plaintext)) return false
        writeOwnDeviceFile(ownDeviceId, RESUME, plaintext, identity)
        return true
    }

    companion object {
        const val ROOT = "Strawberrytag-Sync"
        const val MANIFEST = "$ROOT/manifest.json"
        const val KEY_FILE = "$ROOT/keys/group.key.age"
        const val FORMAT_VERSION = 1L
        const val MAX_FILE_SIZE = 8 * 1024 * 1024
        private const val RESUME = "resume"
        private val fileName = Regex("[a-z0-9]+(-[a-z0-9]+)*")
        private const val MANIFEST_FORMAT = "strawberrytag-sync"
        private const val RESUME_FORMAT = "strawberrytag-sync-resume"
        private const val ENCRYPTION_NONE = "none"
        private const val ENCRYPTION_AGE = "age"
        private const val MAX_WORK_LENGTH = 4096

        fun isValidFileName(name: String) = name.length <= 64 && fileName.matches(name)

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
            if (obj == null || obj["format"] != RESUME_FORMAT) throw SyncException(R.string.sync_device_file_damaged)
            if (obj["device"] != deviceId) throw SyncException(R.string.sync_device_file_foreign)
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
