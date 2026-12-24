package strawberrytag.android.tagging

import org.json.JSONArray
import org.json.JSONObject
import androidx.annotation.StringRes
import strawberrytag.android.R
import strawberrytag.android.UiText

/**
 * Aktionen wie im Desktop-Quavel (`src/tagtable/tagactions.cpp`): Ersetzen, Regex, Groß-/Kleinschreibung,
 * Formatieren, Feld leeren, Leerzeichen bereinigen. Das JSON-Format ist dasselbe, Gruppen lassen sich austauschen.
 */
object TagActions {
    /** Die Reihenfolge ist Teil des JSON-Formats. */
    enum class Type { Replace, ReplaceRegex, Case, Format, Clear, Whitespace }

    enum class CaseMode(@get:StringRes val label: Int) {
        Lower(R.string.case_lower),
        Upper(R.string.case_upper),
        FirstLetter(R.string.case_first_letter),
        Sentence(R.string.case_sentence),
        Title(R.string.case_title),
    }

    data class Action(
        val type: Type = Type.Replace,
        /** Leer = alle Textfelder (nicht bei Format und Clear). */
        val field: String = "",
        val search: String = "",
        val replace: String = "",
        val caseSensitive: Boolean = false,
        val caseMode: CaseMode = CaseMode.Title,
        val format: String = "",
    ) {
        fun toJson() = JSONObject()
            .put("type", type.ordinal).put("field", field).put("search", search).put("replace", replace)
            .put("case_sensitive", caseSensitive).put("case_mode", caseMode.ordinal).put("format", format)

        fun description(): UiText {
            val f = if (field.isEmpty()) UiText.Res(R.string.all_fields) else TagFields.label(field)
            return when (type) {
                Type.Replace -> UiText.Res(R.string.action_replace, search, replace, f)
                Type.ReplaceRegex -> UiText.Res(R.string.action_regex, search, replace, f)
                Type.Case -> UiText.Res(R.string.action_case, f, UiText.Res(caseMode.label))
                Type.Format -> UiText.Res(R.string.action_format, f, format)
                Type.Clear -> UiText.Res(R.string.action_clear, f)
                Type.Whitespace -> UiText.Res(R.string.action_whitespace, f)
            }
        }

        companion object {
            fun fromJson(o: JSONObject) = Action(
                type = Type.entries[o.optInt("type").coerceIn(0, Type.entries.size - 1)],
                field = o.optString("field"),
                search = o.optString("search"),
                replace = o.optString("replace"),
                caseSensitive = o.optBoolean("case_sensitive"),
                caseMode = CaseMode.entries[o.optInt("case_mode", CaseMode.Title.ordinal).coerceIn(0, CaseMode.entries.size - 1)],
                format = o.optString("format"),
            )
        }
    }

    data class Group(val name: String, val actions: List<Action>) {
        fun toJson() = JSONObject().put("name", name).put("actions", JSONArray(actions.map { it.toJson() }))

        companion object {
            fun fromJson(o: JSONObject) = Group(
                o.optString("name"),
                o.optJSONArray("actions")?.let { a -> (0 until a.length()).map { Action.fromJson(a.getJSONObject(it)) } }.orEmpty(),
            )
        }
    }

    private fun isWordSeparator(c: Char) = c.isWhitespace() || c in "-([{/.\"_&+"

    fun changeCase(value: String, mode: CaseMode): String = when (mode) {
        CaseMode.Lower -> value.lowercase()
        CaseMode.Upper -> value.uppercase()
        CaseMode.FirstLetter -> {
            val i = value.indexOfFirst { it.isLetter() }
            if (i < 0) value else value.substring(0, i) + value[i].uppercaseChar() + value.substring(i + 1)
        }
        CaseMode.Sentence -> changeCase(value.lowercase(), CaseMode.FirstLetter)
        CaseMode.Title -> {
            val chars = value.lowercase().toCharArray()
            var wordStart = true
            for (i in chars.indices) {
                val c = chars[i]
                when {
                    wordStart && c.isLetter() -> { chars[i] = c.uppercaseChar(); wordStart = false }
                    isWordSeparator(c) -> wordStart = true
                    c.isLetterOrDigit() -> wordStart = false
                }
            }
            String(chars)
        }
    }

    fun cleanWhitespace(value: String) = value.trim().replace(Regex("\\s+"), " ")

    /**
     * Wendet die Aktionen nacheinander auf die Werte einer Datei an; jede Aktion sieht die Änderungen der vorigen.
     * Gibt nur geänderte Felder zurück.
     */
    fun apply(
        actions: List<Action>, values: Map<String, String>,
        characters: TagFormat.FilenameCharacters = TagFormat.FilenameCharacters.Similar,
    ): Map<String, String> {
        val current = values.toMutableMap()
        for (action in actions) {
            val fields = if (action.field.isEmpty()) TagFields.text else listOf(action.field)
            for (field in fields) {
                if (field !in TagFields.editable) continue
                val old = current[field].orEmpty()
                var new = when (action.type) {
                    Type.Replace -> if (action.search.isEmpty()) old else old.replace(action.search, action.replace, ignoreCase = !action.caseSensitive)
                    Type.ReplaceRegex -> {
                        val regex = if (action.search.isEmpty()) null else runCatching {
                            if (action.caseSensitive) Regex(action.search) else Regex(action.search, RegexOption.IGNORE_CASE)
                        }.getOrNull()
                        // `\1` wie in Mp3tag ist in Kotlin `$1`.
                        regex?.replace(old, action.replace.replace(Regex("""\\(\d)"""), "\\$$1")) ?: old
                    }
                    Type.Case -> changeCase(old, action.caseMode)
                    Type.Format -> if (action.field.isEmpty()) old else TagFormat.format(action.format) { current[it] ?: TagFields.formatValue(it, current) }
                    Type.Clear -> if (action.field.isEmpty()) old else ""
                    Type.Whitespace -> cleanWhitespace(old)
                }
                if (field == TagFields.FILENAME) {
                    if (new.isBlank()) continue
                    new = TagFormat.sanitizeFilename(new, characters)
                }
                current[field] = new
            }
        }
        return current.filter { (k, v) -> values[k].orEmpty() != v }
    }

    /** Vorgegebene Gruppen; [name] liefert den Namen zu einer Text-Ressource. */
    fun defaultGroups(name: (Int) -> String) = listOf(
        Group(
            name(R.string.group_feat),
            listOf(
                Action(Type.ReplaceRegex, "artist", "\\s+(featuring|feat|ft)\\.?\\s+", " feat. "),
                Action(Type.ReplaceRegex, "title", "\\s+(featuring|feat|ft)\\.?\\s+", " feat. "),
            ),
        ),
        Group(
            name(R.string.group_clean_up),
            listOf(
                Action(Type.Whitespace),
                Action(Type.Case, "title", caseMode = CaseMode.Title),
                Action(Type.Case, "album", caseMode = CaseMode.Title),
            ),
        ),
        Group(name(R.string.group_underscores), listOf(Action(Type.Replace, search = "_", replace = " "))),
    )

    fun groupsToJson(groups: List<Group>): String = JSONArray(groups.map { it.toJson() }).toString()
    /** null, wenn sich die Gruppen nicht lesen lassen. */
    fun groupsFromJson(json: String): List<Group>? = runCatching {
        val a = JSONArray(json)
        (0 until a.length()).map { Group.fromJson(a.getJSONObject(it)) }
    }.getOrNull()
}
