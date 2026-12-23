package strawberrytag.android.resume

import android.content.Context
import android.util.AtomicFile
import android.util.Log
import java.io.File
import org.json.JSONArray
import org.json.JSONObject

/**
 * `hoerpositionen.json` im App-Speicher (ohne Android-Cloud-Sicherung, siehe `data_extraction_rules.xml`).
 * Gleiches Format wie am Desktop: `{"version":1,"records":[…]}`.
 */
class ResumeFile(context: Context) {
    private val file = AtomicFile(File(context.filesDir, "hoerpositionen.json"))

    /** Einträge und die vorherigen Stellen. */
    fun read(): Pair<List<ResumeRecord>, List<ResumeRecord>> = try {
        if (!file.baseFile.exists()) emptyList<ResumeRecord>() to emptyList()
        else {
            val json = JSONObject(String(file.readFully(), Charsets.UTF_8))
            fun list(name: String): List<ResumeRecord> {
                val array = json.optJSONArray(name) ?: JSONArray()
                return (0 until array.length()).mapNotNull { i -> array.optJSONObject(i)?.let(::fromJson) }
            }
            list("records") to list("previous")
        }
    } catch (e: Exception) {
        Log.w(TAG, "Lesezeichen nicht lesbar", e)
        emptyList<ResumeRecord>() to emptyList()
    }

    @Synchronized fun write(records: List<ResumeRecord>, previous: List<ResumeRecord>) {
        val array = JSONArray()
        records.forEach { array.put(toJson(it)) }
        val json = JSONObject().put("version", 1).put("records", array)
        if (previous.isNotEmpty()) json.put("previous", JSONArray().apply { previous.forEach { put(toJson(it)) } })
        val bytes = json.toString().toByteArray(Charsets.UTF_8)
        val out = try { file.startWrite() } catch (e: Exception) { Log.w(TAG, "Lesezeichen nicht schreibbar", e); return }
        try {
            out.write(bytes)
            file.finishWrite(out)
        } catch (e: Exception) {
            file.failWrite(out)
            Log.w(TAG, "Lesezeichen nicht schreibbar", e)
        }
    }

    companion object {
        private const val TAG = "ResumeFile"

        fun toJson(r: ResumeRecord): JSONObject = JSONObject().apply { r.extra.forEach { (k, v) -> put(k, v ?: JSONObject.NULL) } }
            .put("work", r.work).put("kind", r.kind).put("track", r.track)
            .put("pos_ms", r.posMs).put("track_dur_ms", r.trackDurMs).put("speed", r.speed)
            .put("state", r.state).put("pinned", r.pinned).put("t", r.t)
            .apply {
                if (r.workAlt.isNotEmpty()) put("work_alt", r.workAlt)
                if (r.trackAlt.isNotEmpty()) put("track_alt", r.trackAlt)
            }

        fun fromJson(o: JSONObject) = ResumeRecord(
            work = o.optString("work"),
            kind = o.optString("kind"),
            track = o.optString("track"),
            posMs = ResumeRecord.safePosition(o.optLong("pos_ms")),
            trackDurMs = ResumeRecord.safePosition(o.optLong("track_dur_ms")),
            speed = o.optDouble("speed", 1.0),
            state = o.optString("state", ResumeRecord.STATE_IN_PROGRESS),
            pinned = o.optBoolean("pinned", false),
            t = o.optString("t"),
            workAlt = o.optString("work_alt"),
            trackAlt = o.optString("track_alt"),
            extra = o.keys().asSequence().filter { it !in KNOWN }.associateWith { o.opt(it) },
        )

        private val KNOWN = setOf("work", "kind", "track", "pos_ms", "track_dur_ms", "speed", "state", "pinned", "t", "work_alt", "track_alt")
    }
}
