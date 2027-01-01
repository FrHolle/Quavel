package strawberrytag.android.sync

import kotlinx.coroutines.CancellationException
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.tagging.TagCheck
import strawberrytag.android.tagging.TagFields
import strawberrytag.android.uiText

/** Setzt um, was der Nutzer in der Vorschau entschieden hat. Als übernommen gilt nur, was danach wirklich in der Datei steht. */
class TagApplier(
    private val store: TagChangeStore,
    /** Wie in [TagProposer]. */
    private val read: (collectionId: Long) -> Map<String, List<String>>?,
    /** Schreibt Felder des Editors; Fehler als Ausnahme. Der Dateiname ist nie mit anderen Werten als genau einem dabei. */
    private val write: suspend (collectionId: Long, fields: Map<String, List<String>>, check: TagCheck) -> Unit,
) {
    class Result(
        /** Geänderte Dateien, IDs im MediaStore. */
        val written: Set<Long>,
        val errors: Map<Long, UiText>,
        /** Zum Zurücknehmen mit [undo]. */
        val undo: List<Taken>,
    )

    class Taken internal constructor(val collectionId: Long, internal val id: Long, internal val field: String, internal val here: List<String>, internal val value: List<String>, internal val undo: TagChangeStore.Undo)

    suspend fun apply(choices: List<TagChoice>): Result {
        val written = LinkedHashSet<Long>()
        val errors = LinkedHashMap<Long, UiText>()
        val undo = ArrayList<Taken>()
        for (list in choices.filter { it.proposal.id != null && it.proposal.collectionId != null }.groupBy { it.proposal.id!! }.values) {
            val proposal = list.first().proposal
            val id = proposal.id!!
            val collectionId = proposal.collectionId!!
            for (choice in list) if (choice.value == null) store.declined(id, proposal.changes, choice.field.name, choice.field.decision.versions)
            val takes = list.filter { it.value != null && it.field.writable }
            if (takes.isEmpty()) continue
            val (now, error) = replace(collectionId, takes.associate { it.field.name to it.field.here }, takes.associate { it.field.name to it.value!! })
            if (error != null) errors[collectionId] = error
            for (choice in takes) {
                val field = choice.field
                val value = choice.value!!
                if (now?.get(field.name) != value) continue
                val taken = store.taken(id, proposal.changes, field.name, field.here, value, field.decision)
                if (value == field.here) continue
                written += collectionId
                undo += Taken(collectionId, id, field.name, field.here, value, taken)
            }
        }
        return Result(written, errors, undo)
    }

    /** Dateien, die sich nicht zurücksetzen lassen, etwa weil sie inzwischen wieder geändert wurden, bleiben, wie sie sind. */
    suspend fun undo(list: List<Taken>): Result {
        val written = LinkedHashSet<Long>()
        val errors = LinkedHashMap<Long, UiText>()
        for ((collectionId, fields) in list.groupBy { it.collectionId }) {
            val (now, error) = replace(collectionId, fields.associate { it.field to it.value }, fields.associate { it.field to it.here })
            if (error != null) errors[collectionId] = error
            for (taken in fields) {
                if (now?.get(taken.field) != taken.here) continue
                store.undone(taken.id, taken.field, taken.here, taken.undo)
                written += collectionId
            }
        }
        return Result(written, errors, emptyList())
    }

    /** Gibt zurück, was danach in der Datei steht, null, wenn sie nicht angefasst wurde oder nicht lesbar ist. */
    private suspend fun replace(collectionId: Long, here: Map<String, List<String>>, value: Map<String, List<String>>): Pair<Map<String, List<String>>?, UiText?> {
        val before = read(collectionId)
        if (before == null || here.any { (field, expected) -> before[field] != expected }) return null to UiText.Res(R.string.tag_changes_outdated)
        val changed = value.filter { (field, new) -> new != here[field] }
        if (changed.isEmpty()) return before to null
        val fields = LinkedHashMap<String, List<String>>()
        for ((field, new) in changed) {
            // Beide Arten von Text stehen in einem Feld: Was den anderen ersetzt, löscht nicht auch den neuen.
            val other = when (field) { "lyrics" -> "synced_lyrics"; "synced_lyrics" -> "lyrics"; else -> null }
            if (new.isEmpty() && other != null && !changed[other].isNullOrEmpty()) continue
            fields += TagSyncFields.toEditor(field, here.getValue(field), new)
        }
        val error = try {
            write(collectionId, fields, TagCheck(here, value))
            null
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            e.uiText()
        }
        return read(collectionId) to error
    }
}
