package strawberrytag.android.sync

import java.util.UUID
import kotlin.math.abs
import strawberrytag.android.data.Song
import strawberrytag.android.resume.toWorkInput

/**
 * Die Titel dieses Geräts, wie der Sync sie kennt. Jeder hat eine Kennung, die Umbenennen und neue Tags übersteht und nie neu vergeben
 * wird, und behält alle früheren Schlüssel und Dateinamen. Andere Module verweisen in eigenen Tabellen darauf. Titel, die aus der
 * Bibliothek verschwinden, bleiben: Fehlen ist nie Löschen. Gleiche Regeln wie `src/sync/syncsongs.cpp` am Desktop.
 */
class SyncSongs(private val state: SyncState) {

    data class Entry(
        val id: Long,
        /** 32 zufällige Hex-Ziffern, nennt den Titel in den Dateien dieses Geräts. */
        val uid: String,
        /** Alle Schlüssel und Dateien, die aktuellen zuerst. */
        val ref: SongRef,
        /** ID im MediaStore, [MISSING], solange der Titel nicht in der Bibliothek ist. */
        val collectionId: Long,
        val location: String,
    ) {
        val isPresent get() = collectionId != MISSING
    }

    /** Ein Titel der Bibliothek. */
    data class LocalSong(val collectionId: Long, val location: String, val ref: SongRef)

    private val entries = HashMap<Long, Entry>()
    private val byLocation = HashMap<String, Long>()
    private val byCollectionId = HashMap<Long, Long>()
    private val present = SongRefIndex()
    private val missing = SongRefIndex()

    init {
        state.loadSongs().forEach(::put)
    }

    @Synchronized fun entry(id: Long): Entry? = entries[id]
    @Synchronized fun ids(): Set<Long> = entries.keys.toSet()
    @Synchronized fun idOf(collectionId: Long): Long? = byCollectionId[collectionId]

    /** Sucht nur unter den Titeln, die jetzt in der Bibliothek sind. */
    @Synchronized fun find(ref: SongRef): SongRefIndex.Result = present.find(ref)

    /**
     * Die ganze Bibliothek. Gibt die Kennungen der Titel zurück, die neu oder wieder da sind oder andere Schlüssel, Dateien oder Texte haben.
     * Verschwundene zuerst, damit eine verschobene Datei ihren Eintrag findet.
     */
    @Synchronized fun update(songs: Collection<LocalSong>): Set<Long> = state.transaction {
        val locations = songs.mapTo(HashSet()) { it.location }
        val ids = songs.mapTo(HashSet()) { it.collectionId }
        for (entry in entries.values.toList()) {
            if (entry.isPresent && entry.location !in locations && entry.collectionId !in ids) setMissing(entry.id, forgetLocation = false)
        }
        songs.mapNotNullTo(LinkedHashSet()) { observe(it, locations) }
    }

    /** Die Kennung, wenn sich etwas geändert hat. */
    private fun observe(song: LocalSong, locations: Set<String>): Long? {
        val id = findEntry(song, locations)
        byLocation[song.location]?.let { if (it != id) setMissing(it, forgetLocation = true) }
        byCollectionId[song.collectionId]?.let { if (it != id) setMissing(it, forgetLocation = false) }
        if (id == null) {
            val entry = Entry(0, UUID.randomUUID().toString().replace("-", ""), song.ref, song.collectionId, song.location)
            return state.insertSong(entry).also { put(entry.copy(id = it)) }
        }
        val old = entries.getValue(id)
        val merged = song.ref.withEarlier(old.ref.keys, old.ref.files)
        val new = old.copy(ref = merged.copy(keys = merged.keys.take(MAX_EARLIER), files = merged.files.take(MAX_EARLIER)), collectionId = song.collectionId, location = song.location)
        if (new == old) return null
        state.updateSong(new)
        put(new)
        return id.takeIf { new.ref != old.ref || !old.isPresent }
    }

    private fun findEntry(song: LocalSong, locations: Set<String>): Long? {
        // Dieselbe Datei, auch mit anderen Tags. Eine Datei, die durch einen anderen Titel gleichen Namens ersetzt wurde, hat eine andere Länge.
        byLocation[song.location]?.let { if (isSameSong(entries.getValue(it), song.ref)) return it }
        // Umbenannt oder verschoben, auch zusammen mit neuen Tags: Der MediaStore behält die ID. Nur nach seinem Neuaufbau vergibt er sie
        // anders, dann liegt die Datei des Eintrags aber noch an ihrem Ort.
        byCollectionId[song.collectionId]?.let { id ->
            val entry = entries.getValue(id)
            if (entry.location !in locations && isSameSong(entry, song.ref)) return id
        }
        // Ein Titel, der fehlte, ist wieder da, oder die Datei wurde außerhalb verschoben.
        return (missing.find(song.ref) as? SongRefIndex.Found)?.id
    }

    /** Ob es noch der Titel des Eintrags sein kann: Ein Schlüssel ist bekannt, oder wenigstens die Länge passt. */
    private fun isSameSong(entry: Entry, ref: SongRef): Boolean =
        ref.keys.any { it in entry.ref.keys } || ref.lengthMs <= 0 || entry.ref.lengthMs <= 0 ||
            abs(ref.lengthMs - entry.ref.lengthMs) <= SongRefIndex.MAX_LENGTH_DIFFERENCE_MS

    private fun setMissing(id: Long, forgetLocation: Boolean) {
        val entry = entries.getValue(id)
        if (!entry.isPresent && !forgetLocation) return
        // Sonst bleibt der Ort: Oft ist die Datei bald wieder da, etwa nach dem Einlegen der Speicherkarte.
        val new = entry.copy(collectionId = MISSING, location = if (forgetLocation) "" else entry.location)
        state.updateSong(new)
        put(new)
    }

    private fun put(entry: Entry) {
        entries[entry.id]?.let { old ->
            if (byLocation[old.location] == entry.id) byLocation -= old.location
            if (byCollectionId[old.collectionId] == entry.id) byCollectionId -= old.collectionId
        }
        entries[entry.id] = entry
        if (entry.location.isNotEmpty()) byLocation[entry.location] = entry.id
        if (entry.isPresent) {
            byCollectionId[entry.collectionId] = entry.id
            missing.remove(entry.id)
            present.set(entry.id, entry.ref)
        } else {
            present.remove(entry.id)
            missing.set(entry.id, entry.ref)
        }
    }

    companion object {
        const val MISSING = -1L
        /** Mehr, als in den Sync-Ordner geschrieben wird, aber nicht unbegrenzt. */
        private const val MAX_EARLIER = 64
    }
}

fun Song.toLocalSong() = SyncSongs.LocalSong(id, relativePath + displayName, SongRef.of(toWorkInput()))
