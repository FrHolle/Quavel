package strawberrytag.android.ui

import androidx.annotation.StringRes
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowForward
import androidx.compose.material.icons.rounded.Album
import androidx.compose.material.icons.rounded.CalendarMonth
import androidx.compose.material.icons.rounded.Numbers
import androidx.compose.material.icons.rounded.Person
import androidx.compose.material.icons.rounded.Style
import androidx.compose.material.icons.rounded.TextFields
import androidx.compose.material.icons.rounded.Title
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import strawberrytag.android.R
import strawberrytag.android.data.Group
import strawberrytag.android.data.LibrarySnapshot
import strawberrytag.android.data.Song
import strawberrytag.android.data.titleIsFilename

/** Prüfung der Werkstatt; die [id] steht in gespeicherten Seiten. */
private data class Check(val id: String, @get:StringRes val title: Int, @get:StringRes val hint: Int, val icon: ImageVector, val match: (Song) -> Boolean)

private val checks = listOf(
    Check("no_artist", R.string.check_no_artist, R.string.check_no_artist_hint, Icons.Rounded.Person) { it.artist.isBlank() },
    Check("no_album", R.string.check_no_album, R.string.check_no_album_hint, Icons.Rounded.Album) { it.album.isBlank() },
    Check("no_track", R.string.check_no_track, R.string.check_no_track_hint, Icons.Rounded.Numbers) { it.track <= 0 },
    Check("no_year", R.string.check_no_year, R.string.check_no_year_hint, Icons.Rounded.CalendarMonth) { it.year <= 0 },
    Check("no_genre", R.string.check_no_genre, R.string.check_no_genre_hint, Icons.Rounded.Style) { it.genre.isBlank() },
    Check("title_is_filename", R.string.check_title_is_filename, R.string.check_title_is_filename_hint, Icons.Rounded.Title) {
        titleIsFilename(it.title, it.displayName)
    },
    Check("underscores", R.string.check_underscores, R.string.check_underscores_hint, Icons.Rounded.TextFields) { '_' in it.title || '_' in it.artist },
)

/** Titel zu einer Prüfung der Werkstatt; null, wenn es nichts mehr zu tun gibt. */
fun workshopGroup(id: String, songs: List<Song>): Group? =
    checks.firstOrNull { it.id == id }?.let { c -> songs.filter(c.match).takeIf { it.isNotEmpty() }?.let { Group(id, it) } }

/** Text-Ressource mit dem Titel einer Prüfung. */
@StringRes
fun checkTitle(id: String): Int? = checks.firstOrNull { it.id == id }?.title

/** Tag-Werkstatt: findet Titel mit lückenhaften Tags; ein Tipp öffnet die Liste, „Tags“ bearbeitet alle auf einmal. */
@Composable
fun TagWorkshopScreen(snapshot: LibrarySnapshot, onOpen: (Group) -> Unit, bottomPadding: Dp) {
    val results = remember(snapshot) { checks.map { c -> c to snapshot.songs.filter(c.match) } }
    LazyColumn(Modifier.fillMaxSize(), contentPadding = PaddingValues(start = 12.dp, end = 12.dp, bottom = bottomPadding + 16.dp)) {
        item {
            Column(Modifier.statusBarsPadding().padding(start = 8.dp, top = 12.dp, bottom = 12.dp)) {
                Text(stringResource(R.string.workshop), style = MaterialTheme.typography.headlineSmall)
                Text(
                    pluralStringResource(R.plurals.workshop_intro, snapshot.songs.size, snapshot.songs.size),
                    style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }
        items(results, key = { it.first.id }) { (check, songs) ->
            Surface(
                shape = RoundedCornerShape(20.dp),
                color = MaterialTheme.colorScheme.surfaceContainer,
                modifier = Modifier.fillMaxWidth().padding(vertical = 4.dp),
            ) {
                Row(
                    Modifier
                        .clickable(enabled = songs.isNotEmpty()) { onOpen(Group(check.id, songs)) }
                        .padding(16.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Surface(
                        shape = RoundedCornerShape(14.dp),
                        color = if (songs.isEmpty()) MaterialTheme.colorScheme.surfaceVariant else MaterialTheme.colorScheme.primaryContainer,
                        modifier = Modifier.size(44.dp),
                    ) { Box(contentAlignment = Alignment.Center) { Icon(check.icon, null) } }
                    Spacer(Modifier.width(14.dp))
                    Column(Modifier.weight(1f)) {
                        Text(stringResource(check.title), fontWeight = FontWeight.SemiBold)
                        Text(stringResource(check.hint), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                    }
                    Text(
                        if (songs.isEmpty()) "✓" else songs.size.toString(),
                        style = MaterialTheme.typography.titleLarge,
                        color = if (songs.isEmpty()) MaterialTheme.colorScheme.tertiary else MaterialTheme.colorScheme.primary,
                    )
                    if (songs.isNotEmpty()) Icon(Icons.AutoMirrored.Rounded.ArrowForward, null, Modifier.padding(start = 8.dp))
                }
            }
        }
    }
}
