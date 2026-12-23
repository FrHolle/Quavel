package strawberrytag.android.resume

import android.content.Context
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import strawberrytag.android.data.Song

/** Erkennung der Hörwerke für die ganze App: Einstellungen, Markierungen und die Alben der Bibliothek. */
object AppWorks {
    private const val PREFS = "hoerpositionen"
    private const val KEY_GENRES = "genres"
    private const val KEY_MARKS = "marks"

    private var library: List<WorkInput> = emptyList()
    private val _resolver = MutableStateFlow(WorkResolver())
    val resolver: StateFlow<WorkResolver> = _resolver.asStateFlow()

    val hasLibrary: Boolean @Synchronized get() = library.isNotEmpty()

    private fun prefs(context: Context) = context.applicationContext.getSharedPreferences(PREFS, Context.MODE_PRIVATE)

    fun genres(context: Context): List<String> =
        prefs(context).getString(KEY_GENRES, null)?.split('\n')?.filter { it.isNotBlank() } ?: WorkKey.DEFAULT_GENRES

    fun setGenres(context: Context, genres: List<String>) {
        prefs(context).edit().putString(KEY_GENRES, genres.joinToString("\n")).apply()
        reload(context)
    }

    fun marks(context: Context): WorkMarks = WorkMarks.fromJson(prefs(context).getString(KEY_MARKS, null))

    fun setMarks(context: Context, marks: WorkMarks) {
        prefs(context).edit().putString(KEY_MARKS, marks.toJson()).apply()
        reload(context)
    }

    @Synchronized fun setLibrary(context: Context, songs: List<Song>) {
        library = songs.map { it.toWorkInput(it.isPodcast, it.isAudiobook) }
        reload(context)
    }

    @Synchronized fun reload(context: Context) {
        _resolver.value = WorkResolver(genres(context), marks(context), library)
    }
}
