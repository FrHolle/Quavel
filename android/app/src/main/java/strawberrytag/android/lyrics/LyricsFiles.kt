package strawberrytag.android.lyrics

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import androidx.annotation.StringRes
import androidx.compose.foundation.layout.Box
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.res.stringResource
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import strawberrytag.android.R
import strawberrytag.android.TextException

/**
 * Songtexte und Transkripte als Datei. Zugegriffen wird nur auf die eine Datei, die in der Auswahl des Systems
 * bestimmt wurde; dafür braucht die App keine Berechtigung.
 */
object LyricsFiles {
    enum class Format(val label: String, val extension: String, val synced: Boolean) {
        Srt("SRT", "srt", true),
        Vtt("WebVTT", "vtt", true),
        Lrc("LRC", "lrc", true),
        Text("Text", "txt", false);

        fun convert(lyrics: String, lengthMs: Long): String = when (this) {
            Srt -> Transcript.toSrt(lyrics, lengthMs)
            Vtt -> Transcript.toVtt(lyrics, lengthMs)
            Lrc -> lyrics
            Text -> Transcript.toText(lyrics)
        }
    }

    class ImportError(@StringRes id: Int) : TextException(id)

    internal suspend fun read(context: Context, uri: Uri): Search.Imported = withContext(Dispatchers.IO) {
        val name = context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)
            ?.use { if (it.moveToFirst()) it.getString(0) else null } ?: context.getString(R.string.file)
        // Ein Byte mehr als erlaubt lesen, damit zu große Dateien auffallen, ohne ganz im Speicher zu landen.
        val data = context.contentResolver.openInputStream(uri)?.use { input ->
            val out = java.io.ByteArrayOutputStream()
            val buffer = ByteArray(64 * 1024)
            while (out.size() <= Transcript.MAX_BYTES) {
                val n = input.read(buffer)
                if (n < 0) break
                out.write(buffer, 0, n)
            }
            out.toByteArray()
        } ?: throw ImportError(R.string.lyrics_file_unreadable)
        Search.Imported(name, check(data))
    }

    /** Songtext aus dem Inhalt einer Datei, mit einer verständlichen Meldung, wenn er sich nicht verwenden lässt. */
    fun check(data: ByteArray): String {
        if (data.size > Transcript.MAX_BYTES) throw ImportError(R.string.lyrics_file_too_large)
        val text = Transcript.import(Transcript.decode(data) ?: throw ImportError(R.string.lyrics_not_text))
        if (text.isBlank()) throw ImportError(R.string.lyrics_file_empty)
        if (text.length > LyricsText.MAX_CHARS) throw ImportError(R.string.lyrics_too_long)
        return text
    }

    suspend fun write(context: Context, uri: Uri, text: String) = withContext(Dispatchers.IO) {
        context.contentResolver.openOutputStream(uri, "wt").use { out ->
            (out ?: throw ImportError(R.string.lyrics_file_not_writable)).write(text.toByteArray())
        }
    }
}

/** „Datei“: Transkript oder Songtext öffnen, den gezeigten Text speichern. */
@Composable
internal fun LyricsFileMenu(lyrics: String, onImport: () -> Unit, onExport: (LyricsFiles.Format) -> Unit) {
    var open by remember { mutableStateOf(false) }
    val synced = remember(lyrics) { Lrc.isSynced(lyrics) }
    Box {
        TextButton(onClick = { open = true }) { Text(stringResource(R.string.file)) }
        DropdownMenu(open, onDismissRequest = { open = false }) {
            DropdownMenuItem(text = { Text(stringResource(R.string.lyrics_open)) }, onClick = { open = false; onImport() })
            if (lyrics.isNotBlank()) {
                HorizontalDivider()
                for (format in LyricsFiles.Format.entries) {
                    if (format.synced && !synced) continue
                    DropdownMenuItem(text = { Text(stringResource(R.string.lyrics_save_as, format.label)) }, onClick = { open = false; onExport(format) })
                }
            }
        }
    }
}
