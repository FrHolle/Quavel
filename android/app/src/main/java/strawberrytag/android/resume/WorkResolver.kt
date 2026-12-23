package strawberrytag.android.resume

import org.json.JSONObject

/** Das Hörwerk, zu dem ein Titel gehört; Felder wie `WorkInfo` am Desktop. */
data class WorkInfo(
    val kind: String,
    val work: String,
    /** Werk-Schlüssel aus den Tags, wenn [work] aus einer MusicBrainz-ID stammt. */
    val workAlt: String,
    val track: String,
    val trackAlt: String,
    val albumKey: String,
    /** Von Hand markiertes Album oder markierter Ordner. */
    val marked: Boolean,
    /** Die Datei ist ein Werk für sich, z. B. eine Podcast-Folge. */
    val single: Boolean,
    /** Der Titel selbst ist Musik, z. B. ein Lied in einem Hörbuch. */
    val musicTrack: Boolean,
)

/** Alben und Ordner „Als Hörbuch/Musik behandeln“; bleibt auf dem Gerät, wird nie abgeglichen. */
data class WorkMarks(val albums: Map<String, String> = emptyMap(), val folders: Map<String, String> = emptyMap()) {
    fun withAlbum(albumKey: String, mark: String) = copy(albums = albums.with(albumKey, mark))

    fun withFolder(folder: String, mark: String) = copy(folders = folders.with(folder.trimEnd('/'), mark))

    /** Markierung des Ordners oder des nächsten markierten Ordners darüber. */
    fun folder(folder: String): String {
        val path = folder.trimEnd('/')
        return folders.filterKeys { path == it || path.startsWith("$it/") }.maxByOrNull { it.key.length }?.value.orEmpty()
    }

    fun toJson(): String = JSONObject().put("albums", JSONObject(albums)).put("folders", JSONObject(folders)).toString()

    companion object {
        const val MUSIC = "music"
        private val valid = setOf(MUSIC, ResumeRecord.KIND_AUDIOBOOK, ResumeRecord.KIND_DRAMA, ResumeRecord.KIND_PODCAST)

        private fun Map<String, String>.with(key: String, mark: String) =
            if (key.isEmpty()) this else if (mark.isEmpty()) this - key else this + (key to mark)

        fun fromJson(json: String?): WorkMarks {
            val o = runCatching { JSONObject(json.orEmpty()) }.getOrNull() ?: return WorkMarks()
            fun read(name: String): Map<String, String> {
                val marks = o.optJSONObject(name) ?: return emptyMap()
                return marks.keys().asSequence().associateWith { marks.optString(it) }.filterValues { it in valid }
            }
            return WorkMarks(read("albums"), read("folders"))
        }
    }
}

/**
 * Entscheidet für ganze Alben, ob sie Hörwerke sind, damit Lieder in einem Hörbuch dazugehören.
 * Gleiche Regeln wie `src/resume/workresolver.cpp`: Markierung, dann Podcast-Folge und `.m4b`,
 * dann das, was den größten Teil der Spielzeit ausmacht.
 */
class WorkResolver(
    private val genres: List<String> = WorkKey.DEFAULT_GENRES,
    private val marks: WorkMarks = WorkMarks(),
    library: List<WorkInput> = emptyList(),
) {
    private data class Album(val kind: String, val musicbrainzId: String)

    private val albums: Map<String, Album> = library.filter { it.album.isNotEmpty() }.groupBy(WorkKey::albumKey).mapValues { albumOf(it.value) }

    private fun albumOf(songs: List<WorkInput>) = Album(kindOfAlbum(songs, genres), sharedAlbumId(songs))

    /** [others]: Titel der Warteschlange, für Alben, die nicht in der Bibliothek sind. */
    fun resolve(input: WorkInput, others: () -> List<WorkInput> = { emptyList() }): WorkInfo? {
        val albumKey = WorkKey.albumKey(input)
        val mark = marks.albums[albumKey] ?: marks.folder(input.folder)
        if (mark == WorkMarks.MUSIC) return null

        val ownKind = WorkKey.detectKind(input, genres)
        val hasAlbum = input.album.isNotEmpty()
        val singleFile = WorkKey.isSingleFile(input)
        val album = if (!hasAlbum) null
        else albums[albumKey] ?: albumOf(others().filter { WorkKey.albumKey(it) == albumKey }.ifEmpty { listOf(input) })
        val kind = when {
            mark.isNotEmpty() -> mark
            ownKind == ResumeRecord.KIND_PODCAST || singleFile || album == null -> ownKind
            else -> album.kind
        }
        if (kind.isEmpty()) return null

        val track = WorkKey.songKey(input)
        val trackAlt = WorkKey.metaKey(input).takeIf { it != track }.orEmpty()
        val single = singleFile || kind == ResumeRecord.KIND_PODCAST || albumKey.isEmpty()
        val id = album?.musicbrainzId.orEmpty()
        return WorkInfo(
            kind = kind,
            work = if (single) track else if (id.isNotEmpty()) "mbalbum:$id" else albumKey,
            workAlt = if (single) trackAlt else if (id.isNotEmpty()) albumKey else "",
            track = track, trackAlt = trackAlt, albumKey = albumKey,
            marked = mark.isNotEmpty(), single = single, musicTrack = ownKind.isEmpty(),
        )
    }

    /** Ob der Titel zum Werk gehört, ohne die anderen Titel seines Albums anzusehen. */
    fun isSameWork(input: WorkInput, info: WorkInfo): Boolean {
        if (WorkKey.albumKey(input) != info.albumKey) return false
        if (info.single) return WorkKey.songKey(input) == info.track
        if (WorkKey.isSingleFile(input)) return false
        return info.marked || WorkKey.detectKind(input, genres) != ResumeRecord.KIND_PODCAST
    }

    companion object {
        /** Woraus der größte Teil der Spielzeit besteht, leer bei mindestens der Hälfte Musik. Ohne alle Längen zählen die Titel. */
        fun kindOfAlbum(songs: List<WorkInput>, genres: List<String> = WorkKey.DEFAULT_GENRES): String {
            val hasLengths = songs.all { it.durationMs > 0 }
            fun weight(s: WorkInput) = if (hasLengths) s.durationMs else 1L
            val byKind = songs.groupBy { WorkKey.detectKind(it, genres) }.mapValues { (_, list) -> list.sumOf(::weight) }
            val audiobook = byKind[ResumeRecord.KIND_AUDIOBOOK] ?: 0
            val drama = byKind[ResumeRecord.KIND_DRAMA] ?: 0
            if ((audiobook + drama) * 2 <= songs.sumOf(::weight)) return ""
            return if (drama > audiobook) ResumeRecord.KIND_DRAMA else ResumeRecord.KIND_AUDIOBOOK
        }

        /** Die MusicBrainz-Album-ID, wenn alle Titel dieselbe haben. */
        fun sharedAlbumId(songs: List<WorkInput>): String = songs.map { it.musicbrainzAlbumId }.distinct().singleOrNull().orEmpty()
    }
}
