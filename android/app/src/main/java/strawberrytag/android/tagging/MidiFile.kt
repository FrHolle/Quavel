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
    /** Größere Dateien werden nicht gelesen, übliche haben weniger als ein MiB. Die Ereignisse brauchen ein Vielfaches davon im Speicher. */
    const val MAX_SIZE = 2 shl 20
    private const val MAX_TEXT = 255
    private const val DEFAULT_TEMPO = 500_000
    /** Bereinigte Dateien haben 50 Mikrosekunden je Tick. */
    private const val NORMALIZED_DIVISION = 10_000
    private const val NORMALIZED_US = 50.0
    /** Größter Abstand zweier Ereignisse, vier Bytes mit je 7 Bit. */
    private const val MAX_DELTA = 0x0FFFFFFFL
    private val EMPTY_TEXT = byteArrayOf(0xFF.toByte(), 1, 0)
    /** Für die Nummer eines Ereignisses, es hat mindestens zwei Bytes. */
    private const val INDEX_BITS = 21
    private const val INDEX_MASK = (1L shl INDEX_BITS) - 1
    private const val MAX_TICK = Long.MAX_VALUE shr INDEX_BITS
    /** Längeres kommt aus beschädigten Dateien. */
    private const val MAX_LENGTH_US = 24.0 * 60 * 60 * 1_000_000

    /** [lengthUs] ist 0, wenn die Länge unbekannt ist. */
    class Info(val title: String, val artist: String, val lengthUs: Long)

    private class TempoChange(val tick: Long, val usPerQuarter: Int)

    fun isMidi(data: ByteArray): Boolean =
        data.size >= 4 && data[0] == 'M'.code.toByte() && data[1] == 'T'.code.toByte() && data[2] == 'h'.code.toByte() && data[3] == 'd'.code.toByte()

    fun isMidi(file: File): Boolean = file.inputStream().use { input -> ByteArray(4).let { input.read(it) == 4 && isMidi(it) } }

    /**
     * Die Ereignisse für den Synthesizer, ohne eigene Objekte, weil eine Datei sehr viele davon haben kann.
     * [keys] enthält Tick und Nummer: So bleibt Gleichzeitiges beim Sortieren in der Reihenfolge der Spuren.
     */
    private class Events(max: Int) {
        val keys = LongArray(max)
        private val data = IntArray(max)
        var count = 0
            private set
        /** Weiter reicht die Zeit in [keys] nicht, das kommt nur in beschädigten Dateien vor. */
        var tooLong = false
            private set

        fun add(tick: Long, status: Int, first: Int, second: Int) {
            if (tick > MAX_TICK) tooLong = true
            keys[count] = tick shl INDEX_BITS or count.toLong()
            data[count++] = status shl 16 or (first shl 8) or second
        }

        fun sort() = keys.sort(0, count)
        fun tick(i: Int): Long = keys[i] ushr INDEX_BITS
        fun event(i: Int): Int = data[(keys[i] and INDEX_MASK).toInt()]
    }

    private class Content(val info: Info, val ticks: Long, val clock: () -> Clock?)

    /** null, wenn die Daten keine MIDI-Datei sind oder keine Spur haben. */
    fun parse(data: ByteArray): Info? = read(data, null)?.info

    /**
     * Dieselbe Musik mit einer Spur und einem festen Tempo, oder null, wenn sich nichts abspielen lässt.
     * Media3 rundet das Tempo sonst auf ganze Schläge je Minute und lehnt abgeschnittene Dateien ab.
     */
    fun normalize(data: ByteArray): ByteArray? {
        if (data.size > MAX_SIZE) return null
        val events = Events(data.size / 2)
        val content = read(data, events) ?: return null
        if (content.info.lengthUs <= 0 || events.tooLong) return null
        val clock = content.clock() ?: return null

        val track = ByteArrayOutputStream()
        track.write(byteArrayOf(0, 0xFF.toByte(), 0x51, 3) + int32(DEFAULT_TEMPO).copyOfRange(1, 4))
        var last = 0L
        fun pause(tick: Long) {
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
        }
        // Gleichzeitiges bleibt in der Reihenfolge der Spuren.
        events.sort()
        for (i in 0 until events.count) {
            pause(events.tick(i))
            val event = events.event(i)
            val status = event shr 16
            track.write(status)
            track.write(event shr 8)
            if (valueCount(status) == 2) track.write(event)
        }
        // Media3 spielt nur bis zum letzten Ereignis, das Ende der Spur zählt dort nicht.
        pause(content.ticks)
        track.write(EMPTY_TEXT)
        pause(content.ticks)
        track.write(byteArrayOf(0xFF.toByte(), 0x2F, 0))

        val header = "MThd".toByteArray() + int32(6) + byteArrayOf(0, 0, 0, 1, (NORMALIZED_DIVISION shr 8).toByte(), NORMALIZED_DIVISION.toByte())
        return header + "MTrk".toByteArray() + int32(track.size()) + track.toByteArray()
    }

    /** Programmwechsel und Kanaldruck haben einen Wert, alle anderen Ereignisse zwei. */
    private fun valueCount(status: Int): Int = if (status and 0xF0 == 0xC0 || status and 0xF0 == 0xD0) 1 else 2

    private fun read(data: ByteArray, events: Events?): Content? {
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

    private class Track(private val data: ByteArray, private var pos: Int, private val end: Int, private val tempos: MutableList<TempoChange>, private val karaoke: MutableList<String>, private val events: Events?) {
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
                        val at = pos
                        val count = valueCount(status)
                        if (!skip(count)) return
                        tick += delta
                        events?.add(tick, status, data[at].u and 0x7F, if (count == 2) data[at + 1].u and 0x7F else 0)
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
