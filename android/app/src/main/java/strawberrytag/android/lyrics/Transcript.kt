package strawberrytag.android.lyrics

import java.nio.ByteBuffer
import java.nio.charset.Charset
import java.nio.charset.CodingErrorAction
import java.util.Locale

/**
 * Wandelt Transkripte mit Zeiten (SRT, WebVTT) in synchronisierten Songtext (LRC) um und zurück.
 * Der Desktop macht dasselbe; beide Seiten prüfen `tests/data/transcripts.json`.
 */
object Transcript {
    /** Größere Dateien werden nicht eingelesen. */
    const val MAX_BYTES = 4 * 1024 * 1024

    /** Eine längere Lücke bekommt eine leere Zeile, damit der letzte Satz nicht bis zum nächsten stehen bleibt. */
    private const val MIN_GAP_MS = 3_000L
    private const val MAX_LAST_LINE_MS = 10_000L

    private data class Cue(val start: Long, val end: Long, val text: String)

    private val time = Regex("""^\s*(?:(\d{1,3}):)?(\d{1,2}):(\d{2})[.,](\d{1,3})\s*-->\s*(?:(\d{1,3}):)?(\d{1,2}):(\d{2})[.,](\d{1,3})(?:\s.*)?$""")
    private val number = Regex("""^\s*\d+\s*$""")
    private val block = Regex("""^(?:NOTE|STYLE|REGION)(?:\s.*)?$""")
    private val voice = Regex("""<v(?:\.[^\s<>]*)?[ \t]+([^<>]*)>""", RegexOption.IGNORE_CASE)
    private val markup = Regex("""</?(?:i|b|u|s|c|v|ruby|rt|lang|font)(?:[.\s][^<>]*)?>|<\d[\d:.]*>|\{\\[^{}]*\}""", RegexOption.IGNORE_CASE)
    private val metadata = Regex("""^\s*\[(ar|ti):([^\]]*)]\s*$""", RegexOption.IGNORE_CASE)

    /** Nur kurze, groß geschriebene Namen, damit ein normaler Satz mit Doppelpunkt kein Sprecher wird. */
    private val speakerName = Regex("""^(\p{Lu}[\p{L}\p{N}.'-]*(?: [\p{Lu}\p{N}][\p{L}\p{N}.'-]*){0,2}): (?=\S)""")

    private fun normalize(text: String) = text.replace("\r\n", "\n").replace('\r', '\n').removePrefix("\uFEFF")

    private fun simplify(text: String) = text.split { it.isWhitespace() }.joinToString(" ")

    private inline fun String.split(isSeparator: (Char) -> Boolean): List<String> {
        val parts = ArrayList<String>()
        val part = StringBuilder()
        for (c in this) {
            if (!isSeparator(c)) { part.append(c); continue }
            if (part.isNotEmpty()) { parts += part.toString(); part.clear() }
        }
        if (part.isNotEmpty()) parts += part.toString()
        return parts
    }

    private fun cueTime(match: MatchResult, group: Int): Long {
        val hours = match.groupValues[group].ifEmpty { "0" }.toLong()
        val minutes = match.groupValues[group + 1].toLong()
        val seconds = match.groupValues[group + 2].toLong()
        if (minutes >= 60 || seconds >= 60) return -1
        return ((hours * 60 + minutes) * 60 + seconds) * 1000 + match.groupValues[group + 3].padEnd(3, '0').toLong()
    }

    private fun parseCues(transcript: String): List<Cue> {
        val lines = normalize(transcript).split('\n')
        val cues = ArrayList<Cue>()
        var speaker = ""

        // Formatierung entfernen; der Name des Sprechers steht nur da, wenn er wechselt.
        fun cueText(raw: String): String {
            val out = StringBuilder()
            var pos = 0
            var haveVoice = false
            for (m in voice.findAll(raw)) {
                val name = simplify(m.groupValues[1])
                out.append(raw, pos, m.range.first)
                if (name.isNotEmpty() && name != speaker) out.append(' ').append(name).append(": ")
                if (name.isNotEmpty()) speaker = name
                haveVoice = true
                pos = m.range.last + 1
            }
            out.append(raw, pos, raw.length)
            if (!haveVoice) speaker = ""
            return simplify(
                markup.replace(out, "").replace("&nbsp;", " ").replace("&lrm;", "").replace("&rlm;", "")
                    .replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&"),
            )
        }

        var i = 0
        while (i < lines.size) {
            val match = time.find(lines[i])
            if (match == null) {
                // Kommentare und Stile reichen bis zur nächsten leeren Zeile.
                if (block.matches(lines[i])) while (i < lines.size && lines[i].isNotBlank()) i++ else i++
                continue
            }
            i++
            val text = ArrayList<String>()
            while (i < lines.size && lines[i].isNotBlank() && !time.containsMatchIn(lines[i])) text += lines[i++]
            // Ohne leere Zeile dazwischen ist die letzte Zeile die Nummer des nächsten Abschnitts.
            if (i < lines.size && lines[i].isNotBlank() && text.isNotEmpty() && number.matches(text.last())) text.removeAt(text.lastIndex)
            val start = cueTime(match, 1)
            if (start < 0) continue
            val clean = cueText(text.joinToString(" "))
            if (clean.isNotEmpty()) cues += Cue(start, maxOf(cueTime(match, 5), start), clean)
        }
        return cues.sortedBy { it.start }
    }

    private fun lrcTime(ms: Long) = String.format(Locale.ROOT, "[%02d:%02d.%02d]", ms / 60_000, ms / 1000 % 60, ms / 10 % 100)

    private fun longTime(ms: Long, separator: Char) =
        String.format(Locale.ROOT, "%02d:%02d:%02d%c%03d", ms / 3_600_000, ms / 60_000 % 60, ms / 1000 % 60, separator, ms % 1000)

    /** LRC zum Transkript, leer, wenn es kein SRT oder WebVTT ist oder keinen Text hat. */
    fun toLrc(transcript: String): String {
        val lines = ArrayList<String>()
        var end = 0L
        for (cue in parseCues(transcript)) {
            if (lines.isNotEmpty() && cue.start - end > MIN_GAP_MS) lines += lrcTime(end)
            lines += lrcTime(cue.start) + cue.text
            end = maxOf(end, cue.end)
        }
        return lines.joinToString("\n")
    }

    private fun lrcToCues(lrc: String, lengthMs: Long): List<Cue> {
        val lines = Lrc.parse(lrc)
        if (lines.isEmpty() || lines.first().timeMs < 0) return emptyList()
        val cues = ArrayList<Cue>()
        // Von hinten, damit die nächste spätere Zeile bekannt ist.
        var next = -1L
        for (i in lines.indices.reversed()) {
            val line = lines[i]
            if (i < lines.lastIndex && lines[i + 1].timeMs > line.timeMs) next = lines[i + 1].timeMs
            if (line.text.isEmpty()) continue
            val end = when {
                next >= 0 -> next - 1
                lengthMs > line.timeMs -> minOf(line.timeMs + MAX_LAST_LINE_MS, lengthMs)
                else -> line.timeMs + MAX_LAST_LINE_MS
            }
            cues += Cue(line.timeMs, maxOf(end, line.timeMs + 1), line.text)
        }
        return cues.asReversed()
    }

    /** Leer, wenn der Songtext keine Zeitmarken hat; [lengthMs] ist 0, wenn die Dauer unbekannt ist. */
    fun toSrt(lrc: String, lengthMs: Long): String = lrcToCues(lrc, lengthMs).withIndex().joinToString("\n") { (i, cue) ->
        "${i + 1}\n${longTime(cue.start, ',')} --> ${longTime(cue.end, ',')}\n${cue.text}\n"
    }

    /** Wie [toSrt], mit Interpret und Titel als Kommentar und den Namen der Sprecher. */
    fun toVtt(lrc: String, lengthMs: Long): String {
        val cues = lrcToCues(lrc, lengthMs)
        if (cues.isEmpty()) return ""
        return buildString {
            append("WEBVTT\n")
            for (line in normalize(lrc).split('\n')) {
                val m = metadata.find(line) ?: continue
                val value = simplify(m.groupValues[2]).replace("-->", "->")
                if (value.isNotEmpty()) append("\nNOTE ").append(if (m.groupValues[1].equals("ar", true)) "Artist: " else "Title: ").append(value).append('\n')
            }
            for (cue in cues) {
                val name = speakerName.find(cue.text)
                append('\n').append(longTime(cue.start, '.')).append(" --> ").append(longTime(cue.end, '.')).append('\n')
                if (name != null) append("<v ").append(name.groupValues[1]).append('>')
                append(cue.text.substring(name?.value?.length ?: 0).replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")).append('\n')
            }
        }
    }

    /** Die Zeilen ohne Zeitmarken; Text ohne Zeitmarken bleibt, wie er ist. */
    fun toText(lrc: String): String {
        if (!Lrc.isSynced(lrc)) return normalize(lrc)
        val lines = Lrc.parse(lrc).map { it.text }.dropWhile { it.isEmpty() }.dropLastWhile { it.isEmpty() }
        return if (lines.isEmpty()) "" else lines.joinToString("\n", postfix = "\n")
    }

    /** Songtext aus einer ausgewählten Datei: Transkripte werden umgewandelt, LRC und Text bleiben. */
    fun import(text: String): String = LyricsText.clean(toLrc(text).ifEmpty { text })

    /** Text aus einer Datei: UTF-8, UTF-16 mit Kennung oder sonst Windows-1252; null bei Binärdaten. */
    fun decode(data: ByteArray): String? {
        val text = when {
            data.size >= 2 && data[0] == 0xFF.toByte() && data[1] == 0xFE.toByte() -> String(data, 2, data.size - 2, Charsets.UTF_16LE)
            data.size >= 2 && data[0] == 0xFE.toByte() && data[1] == 0xFF.toByte() -> String(data, 2, data.size - 2, Charsets.UTF_16BE)
            else -> runCatching {
                Charsets.UTF_8.newDecoder().onMalformedInput(CodingErrorAction.REPORT).onUnmappableCharacter(CodingErrorAction.REPORT)
                    .decode(ByteBuffer.wrap(data)).toString()
            }.getOrElse { String(data, Charset.forName("windows-1252")) }
        }
        return text.takeUnless { '\u0000' in it }
    }
}
