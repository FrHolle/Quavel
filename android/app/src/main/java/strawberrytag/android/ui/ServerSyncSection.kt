package strawberrytag.android.ui

import androidx.annotation.StringRes
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.launch
import strawberrytag.android.R
import strawberrytag.android.UiText
import strawberrytag.android.server.ServerLibrary
import strawberrytag.android.server.sync.ServerContent
import strawberrytag.android.server.sync.ServerSync
import strawberrytag.android.text

private class ContentRow(val content: ServerContent, @get:StringRes val title: Int, @get:StringRes val hint: Int)

private val rows = listOf(
    ContentRow(ServerContent.Positions, R.string.server_sync_positions, R.string.server_sync_positions_hint),
    ContentRow(ServerContent.Ratings, R.string.server_sync_ratings, R.string.server_sync_ratings_hint),
    ContentRow(ServerContent.Playlists, R.string.server_sync_playlists, R.string.server_sync_playlists_hint),
    ContentRow(ServerContent.Queue, R.string.server_sync_queue, R.string.server_sync_queue_hint),
)

/** Schalter für den Abgleich mit dem Server. Jeder fragt erst beim Server nach und zeigt, was sich ändern würde. */
@Composable
internal fun ServerSyncSection() {
    val status by ServerSync.status.collectAsState()
    val scope = rememberCoroutineScope()
    var asking by remember { mutableStateOf<ServerContent?>(null) }
    var preview by remember { mutableStateOf<ServerSync.Preview?>(null) }
    var failed by remember { mutableStateOf<Pair<ServerContent, UiText>?>(null) }

    fun change(content: ServerContent, on: Boolean) {
        if (asking != null) return
        failed = null
        if (!on) return ServerSync.turnOff(content)
        asking = content
        scope.launch {
            try {
                preview = ServerSync.preview(content)
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                failed = content to ServerLibrary.message(e)
            } finally {
                asking = null
            }
        }
    }

    Column {
        Section(stringResource(R.string.server_sync_title))
        Text(
            stringResource(R.string.server_sync_intro), Modifier.padding(horizontal = 20.dp, vertical = 4.dp),
            style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        rows.forEachIndexed { i, row ->
            val on = row.content in status.active
            val hint = failed?.takeIf { it.first == row.content }?.second?.text()
                ?: stringResource(if (asking == row.content) R.string.server_sync_asking else row.hint)
            GroupedRow(
                stringResource(row.title), hint, i, rows.size, onClick = { change(row.content, !on) },
                trailing = { Switch(checked = on, onCheckedChange = { change(row.content, it) }, enabled = asking == null) },
            )
        }
        if (ServerContent.Queue in status.active && status.skipped > 0) Text(
            pluralStringResource(R.plurals.server_sync_queue_skipped, status.skipped, status.skipped), Modifier.padding(horizontal = 20.dp, vertical = 8.dp),
            style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        status.error?.let {
            Text(
                stringResource(R.string.server_sync_waiting, it.text()), Modifier.padding(horizontal = 20.dp, vertical = 8.dp),
                style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.error,
            )
        }
    }

    preview?.let { p ->
        AlertDialog(
            onDismissRequest = { preview = null },
            title = { Text(stringResource(rows.first { it.content == p.content }.title)) },
            text = { Text(previewText(p)) },
            confirmButton = { TextButton(onClick = { preview = null; scope.launch { ServerSync.confirm(p.content) } }) { Text(stringResource(R.string.server_sync_turn_on)) } },
            dismissButton = { TextButton(onClick = { preview = null }) { Text(stringResource(R.string.cancel)) } },
        )
    }
}

@Composable
private fun previewText(p: ServerSync.Preview): String = when (p.content) {
    ServerContent.Positions -> stringResource(R.string.server_sync_positions_preview, p.take, p.send)
    ServerContent.Ratings -> stringResource(R.string.server_sync_ratings_preview)
    ServerContent.Playlists -> stringResource(R.string.server_sync_playlists_preview, p.take, p.send)
    ServerContent.Queue -> pluralStringResource(R.plurals.server_sync_queue_preview, p.take, p.take)
}
