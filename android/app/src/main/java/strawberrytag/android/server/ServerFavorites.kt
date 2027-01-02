package strawberrytag.android.server

import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update

/** IDs der Favoriten auf dem Server, gemeinsam für App, Benachrichtigung und Auto. Nur im Speicher. */
object ServerFavorites {
    private val _ids = MutableStateFlow<Set<String>?>(null)

    /** null, solange nicht geladen. */
    val ids: StateFlow<Set<String>?> = _ids.asStateFlow()

    fun loaded(ids: Set<String>) { _ids.value = ids }

    fun clear() { _ids.value = null }

    fun changed(id: String, starred: Boolean) = _ids.update { ids -> ids?.let { if (starred) it + id else it - id } }

    suspend fun load(client: SubsonicClient) {
        val connection = ServerAccess.changes.value
        val ids = client.starred().mapTo(HashSet()) { it.id }
        // Inzwischen kann ein anderer Server eingerichtet sein.
        if (ServerAccess.changes.value == connection) loaded(ids)
    }

    /** Setzt oder entfernt das Herz; es wechselt erst, wenn der Server zugestimmt hat. */
    suspend fun toggle(client: SubsonicClient, id: String) {
        val starred = id !in (ids.value ?: return)
        client.setStarred(id, starred)
        changed(id, starred)
    }
}
