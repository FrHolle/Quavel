package strawberrytag.android.tagging

import java.io.ByteArrayOutputStream
import java.io.File
import java.nio.ByteBuffer
import java.nio.charset.CharacterCodingException

/**
 * Liest Titel und Länge aus Standard-MIDI-Dateien (`.mid`, `.midi`, `.kar`), entspricht `src/tagger/taggermidi.cpp` des Desktop-Quavel.
 * Tags zum Schreiben haben sie nicht. Beschädigte Dateien werden bis zur ersten ungültigen Stelle gelesen.
 */
object MidiFile {
    /** Größere Dateien werden nicht gelesen, übliche haben weniger als ein MiB. */
    const val MAX_SIZE = 8 shl 20
    private const val MAX_TEXT = 255
    private const val DEFAULT_TEMPO = 500_000
    /** Bereinigte Dateien haben 50 Mikrosekunden je Tick. */
    private const val NORMALIZED_DIVISION = 10_000
    private const val NORMALIZED_US = 50.0
    /** Größter Abstand zweier Ereignisse, vier Bytes mit je 7 Bit. */
    private const val MAX_DELTA = 0x0FFFFFFFL
    private val EMPTY_TEXT = byteArrayOf(0xFF.toByte(), 1, 0)
    /** Längeres kommt aus beschädigten Dateien. */
    private const val MAX_LENGTH_US = 7.0 * 24 * 60 * 60 * 1_000_000

    /** [lengthUs] ist 0, wenn die Länge unbekannt ist. */
    class Info(val title: String, val artist: String, val lengthUs: Long)

    private class TempoChange(val tick: Long, val usPerQuarter: Int)

    fun isMidi(data: ByteArray): Boolean =
        data.size >= 4 && data[0] == 'M'.code.toByte() && data[1] == 'T'.code.toByte() && data[2] == 'h'.code.toByte() && data[3] == 'd'.code.toByte()

    fun isMidi(file: File): Boolean = file.inputStream().use { input -> ByteArray(4).let { input.read(it) == 4 && isMidi(it) } }

    private class Event(val tick: Long, val data: ByteArray)

    private class Content(val info: Info, val ticks: Long, val clock: () -> Clock?)

    /** null, wenn die Daten keine MIDI-Datei sind oder keine Spur haben. */
    fun parse(data: ByteArray): Info? = read(data, null)?.info

    /**
     * Dieselbe Musik mit einer Spur und einem festen Tempo, oder null, wenn sich nichts abspielen lässt.
     * Media3 rundet das Tempo sonst auf ganze Schläge je Minute und lehnt abgeschnittene Dateien ab.
     */
    fun normalize(data: ByteArray): ByteArray? {
        if (data.size > MAX_SIZE) return null
        val events = ArrayList<Event>()
        val content = read(data, events) ?: return null
        if (content.info.lengthUs <= 0) return null
        val clock = content.clock() ?: return null

        val track = ByteArrayOutputStream()
        track.write(byteArrayOf(0, 0xFF.toByte(), 0x51, 3) + int32(DEFAULT_TEMPO).copyOfRange(1, 4))
        var last = 0L
        fun append(tick: Long, event: ByteArray) {
            val now = (clock.us(tick) / NORMALIZED_US + 0.5).toLong()
            var delta = now - last
            last = now
            // Längere Pausen werden mit leeren Texten geteilt.
            while (delta > MAX_DELTA) {
                writeNumber(track, MAX_DELTA)
                track.write(EMPTY_TEXT)
                delta -= MAX_DELTA
            }
            writeNumber(track, delta)
            track.write(event)
        }
        // Gleichzeitiges bleibt in der Reihenfolge der Spuren.
        for (event in events.sortedBy { it.tick }) append(event.tick, event.data)
        // Media3 spielt nur bis zum letzten Ereignis, das Ende der Spur zählt dort nicht.
        append(content.ticks, EMPTY_TEXT)
        append(content.ticks, byteArrayOf(0xFF.toByte(), 0x2F, 0))

        val header = "MThd".toByteArray() + int32(6) + byteArrayOf(0, 0, 0, 1, (NORMALIZED_DIVISION shr 8).toByte(), NORMALIZED_DIVISION.toByte())
        return header + "MTrk".toByteArray() + int32(track.size()) + track.toByteArray()
    }

    private fun read(data: ByteArray, events: MutableList<Event>?): Content? {
        if (!isMidi(data) || data.size < 14) return null
        val headerSize = int32(data, 4)
        if (headerSize < 6 || headerSize > data.size - 8) return null
        val division = data[12].u shl 8 or data[13].u

        val tempos = ArrayList<TempoChange>()
        val karaoke = ArrayList<String>()
        var name: String? = null
        var ticks = 0L
        var pos = 8 + headerSize.toInt()
        while (data.size - pos >= 8) {
            val isTrack = String(data, pos, 4, Charsets.ISO_8859_1) == "MTrk"
            val size = int32(data, pos + 4)
            pos += 8
            // Bei abgeschnittenen Dateien ist die Größe länger als der Rest.
            val end = pos + minOf(size, (data.size - pos).toLong()).toInt()
            if (isTrack) {
                val track = Track(data, pos, end, tempos, karaoke, events).apply { read() }
                // Nur der Name der ersten Spur ist der des Stücks, die anderen nennen meist die Instrumente.
                if (name == null) name = track.name
                ticks = maxOf(ticks, track.tick)
            }
            pos = end
        }
        if (name == null) return null
        val clock = { clock(division, tempos) }
        val length = clock()?.us(ticks) ?: 0.0
        val info = Info(karaoke.firstOrNull() ?: name, karaoke.getOrNull(1).orEmpty(), if (length <= MAX_LENGTH_US) length.toLong() else 0)
        return Content(info, ticks, clock)
    }

    /** null, wenn die Datei keine gültige Zeiteinteilung hat. */
    private fun clock(division: Int, tempos: List<TempoChange>): Clock? = when {
        division and 0x8000 != 0 -> {
            val frames = -(division shr 8).toByte()
            val perFrame = division and 0xFF
            // Das Tempo gilt hier nicht. 29 steht für 29,97 Bilder je Sekunde.
            if (frames <= 0 || perFrame == 0) null
            else Clock(1_000_000.0 / ((if (frames == 29) 30_000 / 1001.0 else frames.toDouble()) * perFrame), division, emptyList())
        }
        division == 0 -> null
        // Die Tempowechsel gelten für alle Spuren.
        else -> Clock(DEFAULT_TEMPO.toDouble() / division, division, tempos.sortedBy { it.tick })
    }

    /** Rechnet aufsteigende Ticks in Zeit um, mit Kommazahlen, weil die Werte beschädigter Dateien nicht in 64 Bit passen. */
    private class Clock(private var usPerTick: Double, private val division: Int, private val tempos: List<TempoChange>) {
        private var us = 0.0
        private var tick = 0L
        private var next = 0

        fun us(tick: Long): Double {
            while (next < tempos.size && tempos[next].tick < tick) {
                val change = tempos[next++]
                advance(change.tick)
                usPerTick = change.usPerQuarter.toDouble() / division
            }
            advance(tick)
            return us
        }

        private fun advance(to: Long) {
            us += (to - tick) * usPerTick
            tick = to
        }
    }

    private class Track(private val data: ByteArray, private var pos: Int, private val end: Int, private val tempos: MutableList<TempoChange>, private val karaoke: MutableList<String>, private val events: MutableList<Event>?) {
        var name = ""
        var tick = 0L

        /** Liest bis zum Ende der Spur oder bis zum ersten ungültigen Ereignis. */
        fun read() {
            var running = 0
            while (pos < end) {
                val delta = number() ?: return
                if (pos >= end) return
                var status = data[pos].u
                if (status >= 0x80) pos++ else status = running
                when {
                    status == 0 -> return
                    status == 0xFF -> {
                        running = 0
                        if (pos >= end) return
                        val type = data[pos++].u
                        val value = block(number() ?: return) ?: return
                        tick += delta
                        when (type) {
                            0x01 -> if (karaoke.size < 2 && String(value, 0, minOf(2, value.size), Charsets.ISO_8859_1) == "@T") {
                                // Karaoke-Dateien nennen so den Titel und danach oft den Interpreten.
                                text(value.copyOfRange(2, value.size)).takeIf { it.isNotEmpty() }?.let(karaoke::add)
                            }
                            0x03 -> if (name.isEmpty()) name = text(value)
                            0x2F -> return
                            0x51 -> if (value.size == 3) {
                                val tempo = value[0].u shl 16 or (value[1].u shl 8) or value[2].u
                                if (tempo > 0) tempos += TempoChange(tick, tempo)
                            }
                        }
                    }
                    status == 0xF0 || status == 0xF7 -> {
                        running = 0
                        if (!skip(number() ?: return)) return
                        tick += delta
                    }
                    status < 0xF0 -> {
                        running = status
                        // Programmwechsel und Kanaldruck haben einen Wert, alle anderen zwei.
                        val value = block(if (status and 0xF0 == 0xC0 || status and 0xF0 == 0xD0) 1 else 2) ?: return
                        tick += delta
                        events?.add(Event(tick, byteArrayOf(status.toByte()) + ByteArray(value.size) { (value[it].u and 0x7F).toByte() }))
                    }
                    // Andere Systemnachrichten gibt es in Dateien nicht.
                    else -> return
                }
            }
        }

        /** Zahl variabler Länge, höchstens vier Bytes mit je 7 Bit. */
        private fun number(): Int? {
            var value = 0
            repeat(4) {
                if (pos >= end) return null
                val b = data[pos++].u
                value = value shl 7 or (b and 0x7F)
                if (b < 0x80) return value
            }
            return null
        }

        private fun skip(count: Int): Boolean {
            if (count > end - pos) return false
            pos += count
            return true
        }

        private fun block(size: Int): ByteArray? {
            val from = pos
            return if (skip(size)) data.copyOfRange(from, from + size) else null
        }
    }

    /** Die Kodierung ist nicht festgelegt: UTF-8, wenn es gültig ist, sonst Latin-1. */
    private fun text(data: ByteArray): String {
        val part = data.copyOf(minOf(data.size, MAX_TEXT * 4))
        val text = try {
            Charsets.UTF_8.newDecoder().decode(ByteBuffer.wrap(part)).toString()
        } catch (_: CharacterCodingException) {
            String(part, Charsets.ISO_8859_1)
        }
        return text.filter { !it.isISOControl() || it.isWhitespace() }.replace(Regex("\\s+"), " ").trim().take(MAX_TEXT)
    }

    private fun int32(value: Int): ByteArray = ByteBuffer.allocate(4).putInt(value).array()

    private fun writeNumber(out: ByteArrayOutputStream, value: Long) {
        for (shift in intArrayOf(21, 14, 7)) if (value shr shift != 0L) out.write((value shr shift and 0x7F or 0x80).toInt())
        out.write((value and 0x7F).toInt())
    }

    private val Byte.u: Int get() = toInt() and 0xFF

    private fun int32(b: ByteArray, at: Int): Long = ByteBuffer.wrap(b, at, 4).int.toLong() and 0xFFFFFFFFL
}
