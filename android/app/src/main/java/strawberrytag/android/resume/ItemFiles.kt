package strawberrytag.android.resume

import java.util.concurrent.ConcurrentHashMap

/**
 * Dateiname und Ordner der Titel in der Warteschlange, nach Medien-ID, für die Erkennung der Hörwerke.
 * Sie bleiben im Prozess der App: Was an einem `MediaItem` steht, geht mit dem laufenden Titel an jede App, die sich mit
 * der Medien-Sitzung verbindet. Mit der Warteschlange gespeichert werden sie über `QueueFile`.
 */
object ItemFiles {
    data class Names(val displayName: String, val relativePath: String)

    private val names = ConcurrentHashMap<String, Names>()

    fun remember(mediaId: String, displayName: String, relativePath: String) {
        names[mediaId] = Names(displayName, relativePath)
    }

    fun of(mediaId: String): Names? = names[mediaId]
}
