package strawberrytag.android.sync

import kotlinx.coroutines.flow.Flow
import strawberrytag.android.UiText

/**
 * Ein Inhalt, der über den Sync-Ordner abgeglichen wird, etwa die Hörpositionen. [AppSync] führt die eingeschalteten Module
 * nacheinander aus, immer nur einen Lauf zugleich.
 */
interface SyncModule {
    class Context(val deviceId: String, /** null bei einem Ordner ohne Verschlüsselung. */ val identity: ByteArray?, val app: String)

    /** Für Module mit [usesSongs]; die ganze Bibliothek ist eingelesen. */
    class Library(val state: SyncState, val songs: SyncSongs)

    class Result(
        val applied: Int = 0,
        /** Probleme mit Dateien einzelner Geräte; sie halten die anderen nicht auf. */
        val errors: List<UiText> = emptyList(),
        /** Die Uhr eines anderen Geräts geht mehr als einen Tag vor. */
        val clockAhead: Boolean = false,
        /** [SyncDocument.WriteResult.COPIED]: Das Gerät bekommt eine neue Geräte-ID. */
        val profileCopied: Boolean = false,
    )

    val enabled: Boolean

    /** Ob der Inhalt auf Titel verweist ([SongRef]) oder etwas in [SyncState] ablegt; dann läuft er erst mit eingelesener Bibliothek. */
    val usesSongs: Boolean get() = false

    /** Es gibt etwas Neues zu schreiben; Wartezeit in Millisekunden, damit mehrere Änderungen zusammen geschrieben werden. */
    val changed: Flow<Long>

    /**
     * Einmal vor dem ersten Lauf. Die Uhr ist für alle Inhalte dieselbe; das Modul stellt sie mit [SyncClock.restore] hinter seinen
     * neuesten gespeicherten Zeitstempel.
     */
    fun attach(clock: SyncClock)

    /** Was das Modul bisher gemacht hat, gehört zur alten Geräte-ID, die im Ordner als weiteres Gerät bleibt. */
    fun deviceIdChanged(deviceId: String)

    /** Dateien der anderen Geräte übernehmen, dann die eigenen schreiben. [library] nur bei [usesSongs]. */
    fun run(folder: SyncFolder, context: Context, library: Library?): Result
}
