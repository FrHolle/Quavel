package strawberrytag.android.sync

import java.io.File
import java.util.Random
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** Gleiche Fälle wie `tests/src/synctagrules_test.cpp` am Desktop. */
class TagChangeRulesTest {
    private val a = listOf("A")
    private val b = listOf("B")
    private val c = listOf("C")

    private fun device(letter: String) = letter.repeat(32)
    private fun time(letter: String, number: Long) = SyncTimestamp(START + number, 0, device(letter))

    private fun stamp(value: Any?) = (value as Map<*, *>).entries.fold(TagStamp()) { all, (letter, number) -> all + time(letter as String, number as Long) }

    @Suppress("UNCHECKED_CAST")
    private fun strings(value: Any?) = (value as List<String>?).orEmpty()

    private fun cases(): Map<String, Any?> {
        val file = listOf("../../tests/data/sync/tag-rules.json", "../tests/data/sync/tag-rules.json").map(::File).first { it.isFile }
        return SyncJson.parseObject(file.readText())!!
    }

    @Suppress("UNCHECKED_CAST")
    private fun Map<String, Any?>.list(field: String) = (getValue(field) as List<Map<String, Any?>>).also { assertTrue(it.isNotEmpty()) }

    private fun orNull(value: Any?) = value.takeIf { it !== SyncJson.JSON_NULL }

    @Test fun values() {
        for (case in cases().list("values")) {
            val field = case["field"] as String
            val values = TagFieldValue.normalize(field, strings(case["in"]))
            assertEquals(case.toString(), case["out"], values)
            assertEquals(case.toString(), case["valid"], TagFieldValue.isValid(field, values))
            assertEquals(case.toString(), values, TagFieldValue.normalize(field, values))
        }
    }

    @Test fun valueLimits() {
        val umlaut = "\u00e4" // Zwei Bytes.
        assertTrue(TagFieldValue.isValid("title", listOf(umlaut.repeat(8192))))
        assertFalse(TagFieldValue.isValid("title", listOf(umlaut.repeat(8192), "a")))
        assertTrue(TagFieldValue.isValid("lyrics", listOf(umlaut.repeat(512 * 1024))))
        assertFalse(TagFieldValue.isValid("lyrics", listOf(umlaut.repeat(512 * 1024) + "a")))
        assertTrue(TagFieldValue.isValid("genre", List(64) { "a" }))
        assertFalse(TagFieldValue.isValid("genre", List(65) { "a" }))
        assertFalse(TagFieldValue.isValid("title", listOf("\uD83C")))
        assertFalse(TagFieldValue.isValid("title", listOf("\uDFB5\uD83C")))
    }

    @Suppress("UNCHECKED_CAST")
    @Test fun decisions() {
        for (case in cases().list("decisions")) {
            val name = case["case"] as String
            val stateMap = case["state"] as Map<String, Any?>
            val state = TagFieldState(known = strings(stateMap["known"]), stamp = stamp(stateMap["stamp"]), declined = (stateMap["declined"] as List<*>).map(::stamp))
            val versions = (case["versions"] as List<Map<String, Any?>>).map { version ->
                TagVersion(device(version["device"] as String), strings(version["value"]), (version["old"] as List<*>).map(::strings), stamp(version["v"]))
            }
            val rules = TagChangeRules(device("a"), (case["last"] as Long).takeIf { it > 0 }?.let { time("a", it) })
            val file = strings(case["file"])
            val decision = rules.decide(state, file, versions)
            assertEquals(name, case["result"], decision.result.name.lowercase())
            assertEquals(name, orNull(case["reason"]), decision.reason?.name?.lowercase())
            assertEquals(name, case["value"], decision.value)
            assertEquals(name, stamp(case["stamp"]), decision.stamp)
            assertEquals(name, (case["acks"] as List<*>).map(::orNull), versions.map { rules.ack(state, it)?.name?.lowercase() })

            // Die Reihenfolge der Geräte ändert nichts.
            val reversed = rules.decide(state, file, versions.reversed())
            assertEquals(name, listOf(decision.result, decision.reason, decision.stamp), listOf(reversed.result, reversed.reason, reversed.stamp))

            // Einmal angewendet, bleibt nichts zu tun.
            when (decision.result) {
                TagDecision.Result.NOTHING -> {}
                TagDecision.Result.MERGE, TagDecision.Result.SUCCESSOR ->
                    assertEquals(name, TagDecision.Result.NOTHING, rules.decide(rules.applied(state, file, decision), decision.value, versions).result)
                TagDecision.Result.CONFLICT -> {
                    val edited = rules.edited(state, file, file, time("a", 200), decision.versions)
                    assertEquals(name, TagDecision.Result.NOTHING, TagChangeRules(device("a"), time("a", 200)).decide(edited, file, versions).result)
                    assertEquals(name, TagDecision.Result.NOTHING, rules.decide(rules.declined(state, decision.versions), file, versions).result)
                }
            }
        }
    }

    /** Ein Konflikt wird auf einem Gerät entschieden und ist für das andere eine normale Änderung. */
    @Test fun decidedForAll() {
        val rulesA = TagChangeRules(device("a"), time("a", 2))
        val rulesB = TagChangeRules(device("b"), time("b", 1))
        var stateA = rulesA.edited(TagFieldState(), a, b, time("a", 1))
        var stateB = rulesB.edited(TagFieldState(), a, c, time("b", 1))

        val conflict = rulesA.decide(stateA, b, listOf(rulesB.ownVersion(stateB)))
        assertEquals(TagDecision.Result.CONFLICT, conflict.result)
        stateA = rulesA.edited(stateA, b, b, time("a", 2), conflict.versions)
        assertEquals(TagStamp(time("a", 2), time("b", 1)), stateA.stamp)
        assertEquals(listOf(a, c), stateA.old)

        val successor = rulesB.decide(stateB, c, listOf(rulesA.ownVersion(stateA)))
        assertEquals(TagDecision.Result.SUCCESSOR, successor.result)
        stateB = rulesB.applied(stateB, c, successor)
        assertEquals(b, stateB.known)
        assertFalse(stateB.own)
        assertEquals(TagAckResult.APPLIED, rulesB.ack(stateB, rulesA.ownVersion(stateA)))
    }

    @Test fun undo() {
        val remote = TagVersion(device("b"), b, listOf(a), TagStamp(time("b", 1)))
        val rules = TagChangeRules(device("a"), time("a", 1))

        // Ein Wert eines anderen Geräts ist wieder offen, ohne neue Änderung.
        val before = TagFieldState()
        val undone = rules.undone(before, rules.applied(before, a, rules.decide(before, a, listOf(remote))), a, time("a", 2))
        assertTrue(undone.stamp.isEmpty)
        assertEquals(TagDecision.Result.SUCCESSOR, rules.decide(undone, a, listOf(remote)).result)

        // Ein eigener Wert kann schon auf anderen Geräten sein.
        val back = rules.undone(before, rules.edited(before, a, c, time("a", 1)), a, time("a", 2))
        assertEquals(TagFieldState(known = a, old = listOf(c), stamp = TagStamp(time("a", 2)), own = true), back)
    }

    @Test fun oldValues() {
        val rules = TagChangeRules(device("a"), time("a", 100))
        var state = TagFieldState()
        for (i in 1..12) state = rules.edited(state, listOf("${i - 1}"), listOf("$i"), time("a", i.toLong()))
        assertEquals(listOf("0", "5", "6", "7", "8", "9", "10", "11").map(::listOf), state.old)
        // Ohne den alten Wert gibt es auf anderen Geräten nichts zu vergleichen.
        assertTrue(rules.edited(TagFieldState(), null, a, time("a", 1)).old.isEmpty())
    }

    @Suppress("UNCHECKED_CAST")
    @Test fun lists() {
        val cases = cases()
        for (case in cases.list("records")) {
            val name = case["case"] as String
            val parsed = TagChangeList.changesFromMap(mapOf("records" to listOf(case["record"])), device("b"))!!
            if (orNull(case["fields"]) == null) {
                assertTrue(name, parsed.records.isEmpty())
                assertEquals(name, 1, parsed.skipped)
                continue
            }
            assertEquals(name, 0, parsed.skipped)
            val change = parsed.records.single()
            assertEquals(name, case["fields"], change.fields.keys.sorted())
            assertEquals(name, strings(case["unsupported"]), change.unsupported)
            assertEquals(name, strings(case["damaged"]), change.damaged)
        }

        // Gelesen und wieder geschrieben ist es dasselbe.
        val complete = cases["complete"] as Map<String, Any?>
        val change = TagChangeList.changesFromMap(complete, device("b"))!!.records.single()
        assertEquals(complete, SyncJson.parseObject(SyncJson.write(TagChangeList.changesToMap(listOf(change)))))
        assertEquals(TagChange.Cover(removed = false, time = time("b", 3)), change.cover)
        assertEquals(listOf("Rock", "Pop"), change.fields.getValue("genre").value)
    }

    @Suppress("UNCHECKED_CAST")
    @Test fun listLimits() {
        val record = ((cases()["complete"] as Map<*, *>)["records"] as List<*>)[0]
        assertNotNull(TagChangeList.changesFromMap(mapOf("records" to List(TagChangeList.MAX_RECORDS) { record }), device("b")))
        assertNull(TagChangeList.changesFromMap(mapOf("records" to List(TagChangeList.MAX_RECORDS + 1) { record }), device("b")))
        assertNull(TagChangeList.changesFromMap(emptyMap(), device("b")))
        assertNull(TagChangeList.changesFromMap(mapOf("records" to 1L), device("b")))

        val stamp = (0 until TagStamp.MAX_DEVICES).fold(TagStamp()) { all, i -> all + SyncTimestamp(START, 0, "%032x".format(i)) }
        assertEquals(stamp, TagStamp.fromMap(stamp.toMap()))
        assertTrue(TagStamp.fromMap((stamp + time("a", 1)).toMap()).isEmpty)
    }

    @Test fun acks() {
        val fields = mapOf("title" to TagAckResult.APPLIED, "genre" to TagAckResult.DECLINED, "album" to TagAckResult.SUPERSEDED)
            .mapValues { TagAck.Field(TagStamp(time("b", 1)), it.value) }
        val ack = TagAck(device("b"), "1".repeat(32), fields)
        val map = SyncJson.parseObject(SyncJson.write(TagChangeList.acksToMap(listOf(ack, ack.copy(fields = emptyMap())))))!!
        val parsed = TagChangeList.acksFromMap(map)!!
        assertEquals(0, parsed.skipped)
        assertEquals(listOf(ack), parsed.records)

        // Ein Ergebnis einer späteren Version ist keine Quittung.
        val later = mapOf("device" to device("b"), "id" to "1".repeat(32), "fields" to mapOf("title" to mapOf("v" to TagStamp(time("b", 1)).toMap(), "result" to "later")))
        val other = TagChangeList.acksFromMap(mapOf("records" to listOf(later, 1L)))!!
        assertEquals(1, other.skipped)
        assertTrue(other.records.single().fields.isEmpty())
    }

    @Test fun simulation() {
        for (seed in 0L until 10_000L) {
            try {
                Simulation(seed).run()
            } catch (e: AssertionError) {
                throw AssertionError("Ablauf $seed", e)
            }
        }
    }

    /**
     * Ein Feld eines Titels auf mehreren Geräten, die es ändern, die Listen verspätet lesen, ablehnen, zurücknehmen, aufräumen, aus einer
     * Sicherung kommen und falsche Uhren haben. Jede Änderung hat eine Nummer. Die Simulation kennt unabhängig von den Ständen alle
     * Änderungen, die zu einem Wert geführt haben.
     */
    private class Simulation(seed: Long) {
        private class Offer(val version: TagVersion?, val changes: Set<Int>, val change: Int)
        private class Publisher(val id: String) {
            /** Alle, die es je gab; die Geräte lesen sie verspätet. */
            val offers = mutableListOf(Offer(null, emptySet(), 0))
        }
        private data class Content(val file: List<String>, val state: TagFieldState = TagFieldState(), val changes: Set<Int> = setOf(0), val change: Int = 0)
        private class Device(var publisher: Int, var content: Content, var clock: Long) {
            var last: SyncTimestamp? = null
            val read = HashMap<Int, Int>()
            /** Was die anderen von diesem Gerät wissen. */
            var acked = TagFieldState()
            var before: Content? = null
            var saved = emptyList<String>()
            /** Kopien der Fassungen des letzten Speicherns; sie können aufgeräumt sein, bevor es zurückgenommen wird. */
            var taken = emptyList<Offer>()
            val kept = ArrayList<Offer>()
            val backups = ArrayList<Content>()
            var declined = false
            var restored = false
        }

        private val random = Random(seed)
        private var ids = 0
        private var nextChange = 1
        private val publishers = ArrayList<Publisher>()
        private val devices = List(number(2, 4)) { i ->
            publishers += Publisher(newId())
            Device(i, Content(value(0)), number(0, 1_000_000).toLong())
        }

        private fun number(from: Int, to: Int) = from + random.nextInt(to - from + 1)
        private fun newId() = "%032x".format(++ids)
        private fun value(number: Int) = listOf("Wert $number")
        private fun id(device: Device) = publishers[device.publisher].id
        private fun rules(device: Device) = TagChangeRules(id(device), device.last)

        private fun now(device: Device): SyncTimestamp {
            device.clock += number(1, 50)
            return SyncTimestamp(START + device.clock, 0, id(device)).also { device.last = it }
        }

        fun run() {
            repeat(number(3, 40)) {
                val device = devices[number(0, devices.size - 1)]
                when (number(0, 99)) {
                    in 0..29 -> save(device, value(number(0, 3)), emptyList())
                    in 30..35 -> device.content = device.content.copy(file = listOf("außerhalb ${number(0, 2)}"))
                    in 36..43 -> undo(device)
                    in 44..51 -> cleanUp(device)
                    in 52..54 -> restore(device)
                    else -> sync(device, false)
                }
                publish(device)
            }

            // Alle lesen alles und entscheiden, bis nichts mehr offen ist.
            var round = 0
            do {
                assertTrue("kein Ende", round++ < 6)
                var changed = false
                for (device in devices) {
                    changed = sync(device, true) || changed
                    publish(device)
                }
            } while (changed)

            // Wer nichts abgelehnt, verloren oder außerhalb geändert hat, hat denselben Wert wie die anderen.
            val values = devices.filter { !it.declined && !it.restored && !it.content.state.stamp.isEmpty && it.content.file == it.content.state.known }
                .mapTo(HashSet()) { it.content.file }
            assertTrue(values.toString(), values.size <= 1)
        }

        private fun publish(device: Device) {
            val content = device.content
            publishers[device.publisher].offers += if (content.state.own) Offer(rules(device).ownVersion(content.state), content.changes, content.change) else Offer(null, emptySet(), 0)
        }

        private fun remember(device: Device, taken: List<Offer>, value: List<String>) {
            device.before = device.content
            device.backups += device.content
            device.taken = taken
            device.saved = value
        }

        private fun save(device: Device, value: List<String>, seen: List<Offer>) {
            remember(device, seen, value)
            val old = device.content
            val rules = rules(device)
            val change = nextChange++
            device.content = Content(
                value, rules.edited(old.state, old.file, value, now(device), seen.map { it.version!! }),
                old.changes + seen.flatMap { it.changes } + change, change,
            )
        }

        private fun undo(device: Device) {
            val before = device.before ?: return
            val after = device.content
            if (after.file != device.saved) return
            val own = before.state.stamp.time(id(device)) != after.state.stamp.time(id(device))
            val state = rules(device).undone(before.state, after.state, before.file, now(device))
            if (own) {
                val change = nextChange++
                device.content = Content(before.file, state, after.changes + change, change)
            } else {
                device.content = before.copy(state = state)
                device.kept += device.taken
            }
            device.before = null
        }

        /** Die eigene Fassung wird nicht mehr gebraucht, wenn alle anderen darüber entschieden haben. */
        private fun cleanUp(device: Device) {
            if (!device.content.state.own) return
            val version = rules(device).ownVersion(device.content.state)
            val decided = publishers.filter { it.id != version.deviceId }.all { publisher ->
                devices.find { id(it) == publisher.id }?.let { rules(it).ack(it.acked, version) } != null
            }
            if (decided) device.content = device.content.copy(state = device.content.state.copy(own = false))
        }

        /** Die App-Daten sind älter als die Dateien, und der Ordner der alten Geräte-ID bleibt. */
        private fun restore(device: Device) {
            val backup = if (device.backups.isNotEmpty() && random.nextBoolean()) device.backups[number(0, device.backups.size - 1)] else device.content
            device.content = backup.copy(file = device.content.file, state = backup.state.copy(own = false))
            device.publisher = publishers.size
            publishers += Publisher(newId())
            device.last = null
            device.acked = TagFieldState()
            device.before = null
            device.restored = true
        }

        private fun sync(device: Device, all: Boolean): Boolean {
            val rules = rules(device)
            val offers = device.kept + publishers.indices.filter { it != device.publisher }.map { i ->
                val latest = publishers[i].offers.size - 1
                val index = if (all) latest else number(device.read[i] ?: 0, latest)
                device.read[i] = index
                publishers[i].offers[index]
            }.filter { it.version != null }
            val old = device.content
            val decision = rules.decide(old.state, old.file, offers.map { it.version!! })
            if (decision.result == TagDecision.Result.NOTHING) {
                device.acked = old.state
                return false
            }
            val counting = offers.filter { it.version in decision.versions }
            assertTrue(counting.isNotEmpty())

            val choice = if (all || decision.result == TagDecision.Result.MERGE) 0 else number(0, 9)
            if (choice >= 8) return false // Später.
            if (choice >= 6) {
                device.content = old.copy(state = rules.declined(old.state, decision.versions))
                device.declined = true
                assertEquals(TagDecision.Result.NOTHING, rules.decide(device.content.state, old.file, offers.map { it.version!! }).result)
            } else if (decision.result == TagDecision.Result.CONFLICT) {
                val values = listOf(old.file) + decision.versions.map { it.value }
                save(device, values[number(0, values.size - 1)], counting)
                assertEquals(decision.stamp + device.last!!, device.content.state.stamp)
            } else {
                val changes = counting.flatMapTo(HashSet()) { it.changes }
                if (decision.result == TagDecision.Result.SUCCESSOR) {
                    // Nichts geht verloren: Der neue Wert stammt von jemandem, der den hiesigen kannte.
                    if (old.state.stamp.isEmpty) assertTrue(counting.any { old.file in it.version!!.old })
                    else assertTrue(old.file == old.state.known && old.change in changes)
                    remember(device, counting, decision.value)
                }
                device.content = Content(decision.value, rules.applied(old.state, old.file, decision), old.changes + changes, counting[0].change)
            }
            device.acked = device.content.state
            return true
        }
    }

    private companion object {
        const val START = 1798761600000L
    }
}
