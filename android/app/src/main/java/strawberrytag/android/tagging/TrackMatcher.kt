package strawberrytag.android.tagging

import java.text.Normalizer
import kotlin.math.abs

/**
 * Ordnet Dateien den Titeln einer Release zu. Früher nur nach Titelnummer und sonst nach der
 * Reihenfolge, was bei fehlenden oder falschen Nummern das falsche Lied ergab.
 *
 * Jetzt bekommt jedes Paar Datei/Titel Punkte, das stärkste Signal zuerst:
 * 1. Fingerabdruck (AcoustID) nennt dieselbe Aufnahme oder genau diese Position der Release.
 * 2. Länge, Titel-Ähnlichkeit und Titelnummer (+ CD) aus den vorhandenen Tags.
 * Die Paare werden nach Punkten vergeben, jeder Titel höchstens einmal; zu schwache Paare bleiben frei.
 */
object TrackMatcher {
    data class FileInfo(
        val title: String,
        val track: Int?,
        val disc: Int?,
        val durationMs: Long,
        val acoustId: List<RecordingMatch> = emptyList(),
        val fileName: String = "",
    )

    /** Zuordnung Index der Datei → Titel der Release; fehlt ein Index, passt keiner sicher genug. */
    fun assign(files: List<FileInfo>, detail: MbReleaseDetail): Map<Int, MbTrack> {
        val pairs = ArrayList<Triple<Int, Int, Double>>()
        for ((fi, f) in files.withIndex()) for ((ti, t) in detail.tracks.withIndex()) {
            val s = score(f, t, detail)
            if (s >= MIN_SCORE) pairs += Triple(fi, ti, s)
        }
        pairs.sortByDescending { it.third }
        val usedFiles = HashSet<Int>(); val usedTracks = HashSet<Int>()
        val result = HashMap<Int, MbTrack>()
        for ((fi, ti, _) in pairs) {
            if (fi in usedFiles || ti in usedTracks) continue
            usedFiles += fi; usedTracks += ti
            result[fi] = detail.tracks[ti]
        }
        return result
    }

    const val MIN_SCORE = 30.0

    fun score(f: FileInfo, t: MbTrack, detail: MbReleaseDetail): Double {
        val multiDisc = detail.discCount > 1
        // Fingerabdruck: sicher, schlägt alle Tag-Hinweise.
        if (t.recordingId.isNotBlank() && f.acoustId.any { it.recordingId == t.recordingId }) {
            return 200.0 + f.acoustId.filter { it.recordingId == t.recordingId }.maxOf { it.score } * 10 + metaScore(f, t, multiDisc) / 10
        }
        if (f.acoustId.any { it.releaseId == detail.release.id && it.position == t.position && (!multiDisc || it.disc == t.disc) }) {
            return 180.0 + metaScore(f, t, multiDisc) / 10
        }
        return metaScore(f, t, multiDisc)
    }

    private fun metaScore(f: FileInfo, t: MbTrack, multiDisc: Boolean): Double {
        var s = 0.0
        if (f.durationMs > 0 && t.lengthMs > 0) {
            val diff = abs(f.durationMs - t.lengthMs) / 1000.0
            s += when {
                diff <= 2 -> 30.0
                diff <= 5 -> 20.0
                diff <= 10 -> 8.0
                diff <= 20 -> 0.0
                else -> -30.0
            }
        }
        // Titel aus dem Tag, sonst aus dem Dateinamen (ohne führende Nummern).
        val name = f.title.ifBlank { f.fileName.replace(Regex("^[\\d\\s._-]+"), "") }
        s += similarity(name, t.title) * 50
        if (f.track != null && f.track == t.position && (!multiDisc || (f.disc ?: 1) == t.disc)) s += 15.0
        return s
    }

    /** 0..1: Anteil gemeinsamer Wörter, Groß-/Kleinschreibung, Akzente und Klammerzusätze egal. */
    fun similarity(a: String, b: String): Double {
        val na = normalize(a); val nb = normalize(b)
        if (na.isEmpty() || nb.isEmpty()) return 0.0
        if (na.joinToString(" ") == nb.joinToString(" ")) return 1.0
        val inter = na.toSet().intersect(nb.toSet()).size.toDouble()
        val union = na.toSet().union(nb.toSet()).size.toDouble()
        return inter / union * 0.9
    }

    private fun normalize(s: String): List<String> {
        val base = Normalizer.normalize(s.lowercase(), Normalizer.Form.NFD).replace(Regex("\\p{M}+"), "")
            .replace(Regex("[(\\[].*?[)\\]]"), " ")
            .replace("&", " and ")
        return base.split(Regex("[^\\p{L}\\p{N}]+")).filter { it.isNotBlank() }
    }

    /** Releases, die die meisten Dateien per Fingerabdruck abdecken, zuerst. */
    data class ReleaseCandidate(val match: RecordingMatch, val files: Int)

    fun releaseCandidates(perFile: List<List<RecordingMatch>>): List<ReleaseCandidate> {
        val cover = HashMap<String, MutableSet<Int>>()
        val best = HashMap<String, RecordingMatch>()
        perFile.forEachIndexed { i, list ->
            for (m in list) {
                if (m.releaseId.isBlank()) continue
                cover.getOrPut(m.releaseId) { HashSet() } += i
                if ((best[m.releaseId]?.score ?: -1.0) < m.score) best[m.releaseId] = m
            }
        }
        return cover.map { (id, files) -> ReleaseCandidate(best.getValue(id), files.size) }
            .sortedWith(compareByDescending<ReleaseCandidate> { it.files }.thenByDescending { it.match.score }.thenBy { it.match.date.ifBlank { "9999" } })
    }
}
