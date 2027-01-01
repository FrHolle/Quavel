package strawberrytag.android.sync

/**
 * Kleiner JSON-Leser und -Schreiber für die Sync-Dateien, ohne Android, damit die Logik auf der JVM testbar ist.
 * Objekte werden zu [LinkedHashMap] (Reihenfolge bleibt), Arrays zu [List], Zahlen zu [Long] oder [Double],
 * `null` zu [JSON_NULL].
 */
object SyncJson {
    /** Das JSON-`null`, damit es sich in Maps von „Feld fehlt“ unterscheidet. */
    val JSON_NULL = Any()

    fun parse(text: String): Any? = Parser(text).run {
        skipSpace()
        val value = readValue(0)
        skipSpace()
        if (position != text.length) error("Daten nach dem Ende")
        value
    }

    fun parseObject(text: String): Map<String, Any?>? = try {
        @Suppress("UNCHECKED_CAST")
        parse(text) as? Map<String, Any?>
    } catch (e: IllegalArgumentException) {
        null
    }

    /**
     * Kompaktes JSON. Unbekannte Objekte (etwa `org.json.JSONObject` aus `hoerpositionen.json`) schreiben sich
     * mit ihrem `toString()`, das bei org.json gültiges JSON ist.
     */
    fun write(value: Any?): String = StringBuilder().also { writeTo(it, value) }.toString()

    private fun writeTo(out: StringBuilder, value: Any?) {
        when (value) {
            null, JSON_NULL -> out.append("null")
            is String -> writeString(out, value)
            is Boolean -> out.append(value)
            is Int, is Long, is Short, is Byte -> out.append(value.toString())
            is Double -> if (value.isFinite()) out.append(numberText(value)) else out.append("null")
            is Float -> writeTo(out, value.toDouble())
            is Number -> out.append(value.toString())
            is Map<*, *> -> {
                out.append('{')
                var first = true
                for ((k, v) in value) {
                    if (!first) out.append(',')
                    first = false
                    writeString(out, k.toString())
                    out.append(':')
                    writeTo(out, v)
                }
                out.append('}')
            }
            is Collection<*> -> {
                out.append('[')
                value.forEachIndexed { i, v -> if (i > 0) out.append(','); writeTo(out, v) }
                out.append(']')
            }
            else -> out.append(value.toString())
        }
    }

    private fun numberText(d: Double): String =
        if (d == Math.rint(d) && Math.abs(d) < 1e15) d.toLong().toString() else d.toString()

    private fun writeString(out: StringBuilder, s: String) {
        out.append('"')
        for (c in s) {
            when (c) {
                '"' -> out.append("\\\"")
                '\\' -> out.append("\\\\")
                '\n' -> out.append("\\n")
                '\r' -> out.append("\\r")
                '\t' -> out.append("\\t")
                '\b' -> out.append("\\b")
                '\u000c' -> out.append("\\f")
                else -> if (c < ' ') out.append(String.format("\\u%04x", c.code)) else out.append(c)
            }
        }
        out.append('"')
    }

    /** Mehr Werte stehen in keiner Sync-Datei. Winzige Werte bräuchten sonst ein Vielfaches der Dateigröße an Speicher. */
    internal const val MAX_VALUES = 2_000_000

    private class Parser(val text: String) {
        var position = 0
        private var values = 0

        fun error(what: String): Nothing = throw IllegalArgumentException("JSON: $what bei Zeichen $position")

        fun skipSpace() {
            while (position < text.length && text[position] in " \t\r\n") position++
        }

        fun readValue(depth: Int): Any? {
            if (depth > 64) error("zu tief verschachtelt")
            if (++values > MAX_VALUES) error("zu viele Werte")
            if (position >= text.length) error("unerwartetes Ende")
            return when (val c = text[position]) {
                '{' -> readObject(depth)
                '[' -> readArray(depth)
                '"' -> readString()
                't' -> literal("true", true)
                'f' -> literal("false", false)
                'n' -> literal("null", JSON_NULL)
                else -> if (c == '-' || c in '0'..'9') readNumber() else error("unerwartetes Zeichen")
            }
        }

        fun literal(word: String, value: Any): Any {
            if (!text.startsWith(word, position)) error("unerwartetes Wort")
            position += word.length
            return value
        }

        fun readObject(depth: Int): Map<String, Any?> {
            val map = LinkedHashMap<String, Any?>()
            position++
            skipSpace()
            if (position < text.length && text[position] == '}') { position++; return map }
            while (true) {
                skipSpace()
                if (position >= text.length || text[position] != '"') error("Name erwartet")
                val key = readString()
                skipSpace()
                if (position >= text.length || text[position] != ':') error("„:“ erwartet")
                position++
                skipSpace()
                map[key] = readValue(depth + 1)
                skipSpace()
                if (position >= text.length) error("unerwartetes Ende")
                when (text[position++]) {
                    ',' -> continue
                    '}' -> return map
                    else -> error("„,“ oder „}“ erwartet")
                }
            }
        }

        fun readArray(depth: Int): List<Any?> {
            val list = ArrayList<Any?>()
            position++
            skipSpace()
            if (position < text.length && text[position] == ']') { position++; return list }
            while (true) {
                skipSpace()
                list += readValue(depth + 1)
                skipSpace()
                if (position >= text.length) error("unerwartetes Ende")
                when (text[position++]) {
                    ',' -> continue
                    ']' -> return list
                    else -> error("„,“ oder „]“ erwartet")
                }
            }
        }

        fun readString(): String {
            position++
            val out = StringBuilder()
            while (true) {
                if (position >= text.length) error("unerwartetes Ende")
                val c = text[position++]
                when {
                    c == '"' -> return out.toString()
                    c == '\\' -> {
                        if (position >= text.length) error("unerwartetes Ende")
                        when (val e = text[position++]) {
                            '"', '\\', '/' -> out.append(e)
                            'b' -> out.append('\b')
                            'f' -> out.append('\u000c')
                            'n' -> out.append('\n')
                            'r' -> out.append('\r')
                            't' -> out.append('\t')
                            'u' -> {
                                if (position + 4 > text.length) error("unerwartetes Ende")
                                out.append(text.substring(position, position + 4).toIntOrNull(16)?.toChar() ?: error("falsches \\u"))
                                position += 4
                            }
                            else -> error("falsches Escape")
                        }
                    }
                    c < ' ' -> error("Steuerzeichen in Zeichenkette")
                    else -> out.append(c)
                }
            }
        }

        fun readNumber(): Any {
            val start = position
            if (text[position] == '-') position++
            while (position < text.length && (text[position].isDigit() || text[position] in ".eE+-")) position++
            val s = text.substring(start, position)
            if (s.none { it == '.' || it == 'e' || it == 'E' }) s.toLongOrNull()?.let { return it }
            return s.toDoubleOrNull()?.takeIf { it.isFinite() } ?: error("falsche Zahl")
        }
    }
}
