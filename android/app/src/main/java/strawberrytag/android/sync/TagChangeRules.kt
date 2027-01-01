package strawberrytag.android.sync

import java.text.Normalizer

/*
 * Die Regeln für Tag-Änderungen mehrerer Geräte, für ein Feld eines Titels (docs/sync-tags-format-v1.md). Hier wird nichts gelesen oder
 * geschrieben. Gleiche Regeln wie `src/sync/tagchangerules.cpp` am Desktop, beide geprüft mit `tests/data/sync/tag-rules.json`.
 */

/**
 * Welche Änderungen in einem Wert stecken: je Gerät die letzte. Ein Wert löst einen anderen nur ab, wenn sein Stand dessen Stand enthält.
 * Verglichen werden nur Zeitstempel desselben Geräts, eine falsch gehende Uhr ändert also nichts.
 */
class TagStamp private constructor(private val byDevice: Map<String, SyncTimestamp>) {
    constructor() : this(emptyMap())
    constructor(vararg times: SyncTimestamp) : this(times.fold(TagStamp()) { stamp, time -> stamp + time }.byDevice)

    val isEmpty get() = byDevice.isEmpty()
    val times get() = byDevice.values

    /** null, wenn keine Änderung des Geräts enthalten ist. */
    fun time(deviceId: String): SyncTimestamp? = byDevice[deviceId]

    /** Geht nur vorwärts. */
    operator fun plus(time: SyncTimestamp): TagStamp {
        val old = byDevice[time.device]
        return if (old != null && old >= time) this else TagStamp(byDevice + (time.device to time))
    }

    operator fun plus(other: TagStamp): TagStamp = other.times.fold(this) { stamp, time -> stamp + time }

    fun without(deviceId: String) = TagStamp(byDevice - deviceId)

    /** Auch bei Gleichheit wahr. */
    fun contains(other: TagStamp) = other.times.all { time -> byDevice[time.device]?.let { it >= time } == true }

    override fun equals(other: Any?) = other is TagStamp && byDevice == other.byDevice
    override fun hashCode() = byDevice.hashCode()
    override fun toString() = byDevice.values.toString()

    fun toMap(): Map<String, Any?> = byDevice.toSortedMap().mapValues { it.value.toString() }

    companion object {
        const val MAX_DEVICES = 64

        /** Leer, wenn etwas darin beschädigt ist. */
        fun fromMap(value: Any?): TagStamp {
            val map = value as? Map<*, *> ?: return TagStamp()
            if (map.size > MAX_DEVICES) return TagStamp()
            return map.entries.fold(TagStamp()) { stamp, (device, text) ->
                val time = (text as? String)?.let(SyncTimestamp::parse)
                if (time == null || time.ms <= 0 || time.device != device || time.toString() != text) return TagStamp()
                stamp + time
            }
        }
    }
}

/** Die Werte eines Felds, wie sie verglichen und übertragen werden, immer als Liste. Eine leere Liste ist ein Feld, das es nicht gibt. */
object TagFieldValue {
    const val MAX_VALUES = 64
    const val MAX_BYTES = 16 * 1024
    const val MAX_LYRICS_BYTES = 1024 * 1024

    private val fields = setOf(
        "title", "artist", "album", "albumartist", "position", "year", "genre", "composer", "performer", "grouping", "comment",
        "lyrics", "synced_lyrics", "filename",
    )

    fun isKnownField(field: String) = field in fields

    /** Was nicht zählt: Unicode-Form, Zeilenenden und Leerraum am Rand. Jahr und Position bestehen nur aus den Zahlen. */
    fun normalize(field: String, values: List<String>): List<String> {
        if (field == "position") {
            val result = values.map { normalizeTrack(normalizeText(it)) }.toMutableList()
            while (result.size < 2) result += ""
            return if (result.all { it.isEmpty() }) emptyList() else result
        }
        return values.map(::normalizeText).map { if (field == "year") normalizeYear(it) else it }.filter { it.isNotEmpty() }
    }

    /** Ob vereinheitlichte Werte in den Sync-Ordner geschrieben oder von dort übernommen werden können. */
    fun isValid(field: String, values: List<String>): Boolean {
        if (!isKnownField(field) || values.size > MAX_VALUES || !values.all(::hasValidCharacters)) return false
        val lyrics = field == "lyrics" || field == "synced_lyrics"
        if (values.sumOf { it.toByteArray(Charsets.UTF_8).size } > (if (lyrics) MAX_LYRICS_BYTES else MAX_BYTES)) return false
        return when (field) {
            "lyrics", "synced_lyrics" -> values.size <= 1
            "year" -> values.isEmpty() || values.size == 1 && isNumber(values[0]) && values[0].length <= 4
            "position" -> values.isEmpty() || values.size == 2 && values.all { it.isEmpty() || isNumber(it) && it.length <= 5 }
            // Nie ein Pfad: Der Name kann nicht in einen anderen Ordner führen.
            "filename" -> values.size == 1 && values[0].let { it.isNotEmpty() && it != "." && it != ".." && it.none { c -> c in "/\\\n\t" } }
            else -> true
        }
    }

    private fun isNumber(text: String) = text.isNotEmpty() && text.all { it in '0'..'9' }

    /** „03“ ist „3“, „0“ ist gar keine Zahl. */
    private fun plainNumber(digits: String) = digits.trimStart('0')

    /** Nicht [String.trim]: Die andere App muss dieselben Zeichen entfernen. */
    private fun normalizeText(text: String) =
        Normalizer.normalize(text, Normalizer.Form.NFC).replace("\r\n", "\n").replace('\r', '\n').trim(' ', '\t', '\n')

    /** „2004-05-01“ ist „2004“. Was kein Jahr ist, bleibt, damit es als anderer Wert erkannt wird. */
    private fun normalizeYear(text: String): String {
        val year = text.take(4)
        return if (isNumber(year) && (text.length <= 4 || text[4] !in '0'..'9')) plainNumber(year) else text
    }

    /** „3/12“ ist „3“. */
    private fun normalizeTrack(text: String): String {
        val number = normalizeText(text.substringBefore('/'))
        return if (isNumber(number)) plainNumber(number) else if (number.isEmpty()) "" else text
    }

    private fun hasValidCharacters(text: String): Boolean {
        var i = 0
        while (i < text.length) {
            val c = text[i]
            if (c.isISOControl() && c != '\n' && c != '\t') return false
            if (c.isHighSurrogate() && i + 1 < text.length && text[i + 1].isLowSurrogate()) i++ else if (c.isSurrogate()) return false
            i++
        }
        return true
    }
}

/** Ein Wert eines Felds, wie ihn ein Gerät anbietet. Alle Werte sind vereinheitlicht. */
data class TagVersion(
    val deviceId: String,
    val value: List<String>,
    /** Die Werte, die er ersetzt hat, der ursprüngliche zuerst. Nur für Geräte, die zu dem Feld noch keinen Stand haben. Leer, wenn unbekannt. */
    val old: List<List<String>>,
    val stamp: TagStamp,
)

/** Was sich dieses Gerät zu einem Feld merkt. Es bleibt auch nach dem Aufräumen der Listen, sonst wären spätere Änderungen nicht einzuordnen. */
data class TagFieldState(
    /** Der Wert, den diese App zuletzt geschrieben oder gesehen hat. Gilt nur mit Stand. */
    val known: List<String> = emptyList(),
    val old: List<List<String>> = emptyList(),
    /** Leer, wenn das Feld noch auf keinem Gerät geändert wurde. */
    val stamp: TagStamp = TagStamp(),
    /** Fassungen, die auf diesem Gerät nicht gewünscht sind. */
    val declined: List<TagStamp> = emptyList(),
    /** Dieses Gerät bietet den bekannten Wert den anderen an. */
    val own: Boolean = false,
) {
    companion object {
        const val MAX_OLD = 8
    }
}

data class TagDecision(
    val result: Result,
    /** Nur bei [Result.CONFLICT]. */
    val reason: Reason? = null,
    /** Bei [Result.MERGE] und [Result.SUCCESSOR]. */
    val value: List<String> = emptyList(),
    /** Die Fassungen, die zählen. */
    val versions: List<TagVersion> = emptyList(),
    /** Alles, was nach dem Anwenden enthalten ist, oder nachdem der Nutzer für alle Geräte entschieden hat. */
    val stamp: TagStamp = TagStamp(),
) {
    enum class Result {
        /** Alles ist schon bekannt. */
        NOTHING,
        /** Die Datei hat den Wert schon, nur die Stände werden vereinigt. */
        MERGE,
        /** Kann übernommen werden, es geht nichts verloren. */
        SUCCESSOR,
        /** Das kann nur der Nutzer entscheiden. */
        CONFLICT,
    }

    enum class Reason {
        /** Auf mehreren Geräten geändert, ohne voneinander zu wissen. */
        INDEPENDENT,
        /** In der Datei steht ein Wert, den diese App nicht geschrieben hat. */
        CHANGED_OUTSIDE,
        /** Anderswo von einem anderen Wert aus geändert als dem hiesigen. */
        UNKNOWN_START,
        /** Die Liste will eine Änderung dieses Geräts enthalten, die es nie gab. */
        UNTRUSTED,
    }
}

enum class TagAckResult {
    /** Der Wert ist hier. */
    APPLIED,
    /** Durch einen späteren ersetzt. */
    SUPERSEDED,
    DECLINED,
}

/** [ownLast] ist der letzte Zeitstempel, den dieses Gerät vergeben hat, null, wenn noch keinen. */
class TagChangeRules(private val ownDeviceId: String, private val ownLast: SyncTimestamp?) {

    private class Candidate(val version: TagVersion, val trusted: Boolean)

    /** [fileValue] steht jetzt in der Datei. */
    fun decide(state: TagFieldState, fileValue: List<String>, versions: List<TagVersion>): TagDecision {
        val open = versions.map { version ->
            val stamp = trusted(version.stamp)
            Candidate(version.copy(stamp = stamp), stamp == version.stamp)
        }.filterNot { isIncluded(state, it.version) || isDeclined(state, it.version.stamp) }
        val candidates = open.filterNot { candidate ->
            open.any { it.trusted && it.version.stamp != candidate.version.stamp && it.version.stamp.contains(candidate.version.stamp) }
        }
        if (candidates.isEmpty()) return TagDecision(TagDecision.Result.NOTHING, stamp = state.stamp)

        val counting = candidates.map { it.version }
        val stamp = counting.fold(state.stamp) { all, version -> all + version.stamp }
        val value = counting[0].value
        val sameValue = counting.all { it.value == value }
        if (sameValue && value == fileValue) return TagDecision(TagDecision.Result.MERGE, null, value, counting, stamp)

        val hasStamp = !state.stamp.isEmpty
        val changedOutside = hasStamp && state.known != fileValue
        val follows = candidates.any {
            it.trusted && if (hasStamp) it.version.stamp != state.stamp && it.version.stamp.contains(state.stamp) else fileValue in it.version.old
        }
        if (sameValue && follows && !changedOutside) return TagDecision(TagDecision.Result.SUCCESSOR, null, value, counting, stamp)

        val reason = when {
            changedOutside -> TagDecision.Reason.CHANGED_OUTSIDE
            candidates.any { !it.trusted } -> TagDecision.Reason.UNTRUSTED
            sameValue && !hasStamp -> TagDecision.Reason.UNKNOWN_START
            else -> TagDecision.Reason.INDEPENDENT
        }
        return TagDecision(TagDecision.Result.CONFLICT, reason, emptyList(), counting, stamp)
    }

    /** Nach [TagDecision.Result.MERGE], oder nachdem der Wert von [TagDecision.Result.SUCCESSOR] geschrieben ist. */
    fun applied(state: TagFieldState, fileValue: List<String>, decision: TagDecision): TagFieldState {
        if (decision.result != TagDecision.Result.MERGE && decision.result != TagDecision.Result.SUCCESSOR) return state
        return state.copy(
            known = decision.value,
            old = oldValues(decision.versions.flatMap { it.old } + state.old + listOf(fileValue), decision.value),
            stamp = decision.stamp,
            // Ein anderes Gerät bietet den Wert schon an. Die eigene Fassung bleibt nur, wenn sie dieselbe ist.
            own = state.own && state.known == decision.value,
        ).withoutIncludedDeclined()
    }

    /**
     * Nachdem der Nutzer das Feld hier geändert oder einen Konflikt für alle Geräte entschieden hat; dann sind [seen] die Fassungen des
     * Konflikts. [oldValue] stand vorher in der Datei, null, wenn er nicht lesbar war.
     */
    fun edited(state: TagFieldState, oldValue: List<String>?, newValue: List<String>, time: SyncTimestamp, seen: List<TagVersion> = emptyList()) =
        TagFieldState(
            known = newValue,
            old = oldValues(state.old + seen.flatMap { it.old + listOf(it.value) } + listOfNotNull(oldValue), newValue),
            stamp = seen.fold(state.stamp) { all, version -> all + trusted(version.stamp) } + time,
            declined = state.declined,
            own = true,
        ).withoutIncludedDeclined()

    /** Der Nutzer will diese Fassungen auf diesem Gerät nicht. */
    fun declined(state: TagFieldState, versions: List<TagVersion>): TagFieldState = versions.fold(state) { result, version ->
        val stamp = trusted(version.stamp)
        if (isDeclined(result, stamp)) result else result.copy(declined = result.declined.filterNot { stamp.contains(it) } + stamp)
    }

    /**
     * Nach dem Zurücknehmen. [before] galt vor dem Speichern, [after] danach, [fileValue] steht jetzt wieder in der Datei. Ein Wert eines
     * anderen Geräts ist wieder offen. Ein Wert dieses Geräts kann schon auf anderen sein, zurück ist dann eine neue Änderung.
     */
    fun undone(before: TagFieldState, after: TagFieldState, fileValue: List<String>, time: SyncTimestamp): TagFieldState =
        if (before.stamp.time(ownDeviceId) == after.stamp.time(ownDeviceId)) before else edited(after, after.known, fileValue, time)

    /** null, solange nichts entschieden ist. */
    fun ack(state: TagFieldState, version: TagVersion): TagAckResult? {
        val trusted = version.copy(stamp = trusted(version.stamp))
        return when {
            isIncluded(state, trusted) -> if (state.known == version.value) TagAckResult.APPLIED else TagAckResult.SUPERSEDED
            isDeclined(state, trusted.stamp) -> TagAckResult.DECLINED
            else -> null
        }
    }

    /** Für [TagFieldState.own]. */
    fun ownVersion(state: TagFieldState) = TagVersion(ownDeviceId, state.known, state.old, state.stamp)

    /** Der Stand ohne Änderungen dieses Geräts, die es nie gemacht hat. */
    private fun trusted(stamp: TagStamp): TagStamp {
        val own = stamp.time(ownDeviceId) ?: return stamp
        if (ownLast != null && own <= ownLast) return stamp
        return stamp.without(ownDeviceId).let { if (ownLast != null) it + ownLast else it }
    }

    /**
     * Derselbe Stand mit einem anderen Wert kann aus diesen Regeln nicht entstehen. Er wird nicht übergangen, sonst blieben die Geräte ohne
     * Hinweis verschieden.
     */
    private fun isIncluded(state: TagFieldState, version: TagVersion) =
        state.stamp.contains(version.stamp) && (state.stamp != version.stamp || state.known == version.value)

    private fun isDeclined(state: TagFieldState, stamp: TagStamp) = state.declined.any { it.contains(stamp) }

    private fun TagFieldState.withoutIncludedDeclined() = copy(declined = declined.filterNot { stamp.contains(it) })

    private fun oldValues(values: List<List<String>>, current: List<String>): List<List<String>> {
        val result = values.filter { it != current }.distinct()
        // Der ursprüngliche Wert ist auf einem Gerät, das alles verpasst hat, der wahrscheinlichste.
        return if (result.size <= TagFieldState.MAX_OLD) result else result.take(1) + result.takeLast(TagFieldState.MAX_OLD - 1)
    }
}
