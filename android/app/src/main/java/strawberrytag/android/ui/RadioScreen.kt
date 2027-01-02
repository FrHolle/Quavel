package strawberrytag.android.ui

import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Favorite
import androidx.compose.material.icons.rounded.FavoriteBorder
import androidx.compose.material.icons.rounded.MoreVert
import androidx.compose.material.icons.rounded.Radio
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Checkbox
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import java.text.Collator
import java.util.Locale
import strawberrytag.android.R
import strawberrytag.android.playback.PlayerState
import strawberrytag.android.playback.RadioItems
import strawberrytag.android.radio.RadioStation
import strawberrytag.android.radio.StationFile
import strawberrytag.android.text

/** Reiter „Radio“: Favoriten, eigene Sender, Sender des eigenen Servers und die Suche im Senderverzeichnis. */
@Composable
fun RadioTab(
    model: RadioModel,
    /** Filtert die gemerkten Sender; ins Netz geht nur [SearchFields]. */
    query: String,
    currentMediaId: String?,
    padding: PaddingValues,
    covered: Boolean,
    onPlay: (RadioStation) -> Unit,
) {
    val saved by model.saved.collectAsState()
    val server by model.server.collectAsState()
    val search by model.search.collectAsState()
    val busy by model.busy.collectAsState()
    val entries by model.import.collectAsState()
    var searching by rememberSaveable { mutableStateOf(false) }
    var editing by remember { mutableStateOf<RadioStation?>(null) }
    var adding by rememberSaveable { mutableStateOf(false) }
    var deleting by remember { mutableStateOf<RadioStation?>(null) }
    var exportHint by rememberSaveable { mutableStateOf(false) }
    val exporter = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("audio/x-mpegurl")) { uri -> uri?.let(model::export) }
    // Alle Dateien: Viele Speicher kennen den Typ dieser Listen nicht. Der Inhalt wird geprüft.
    val importer = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri -> uri?.let(model::readFile) }

    fun endSearch() { searching = false; model.endSearch() }
    BackHandler(enabled = searching && !covered) { endSearch() }

    @Composable
    fun row(station: RadioStation, showImage: Boolean) = StationRow(
        station, station.mediaId == currentMediaId, saved.isFavorite(station), showImage,
        onClick = { onPlay(station) },
        onFavorite = { model.setFavorite(station, !saved.isFavorite(station)) },
        onEdit = { editing = station }.takeIf { station.source == RadioStation.Source.OWN },
        onDelete = { deleting = station }.takeIf { station.source == RadioStation.Source.OWN },
    )

    fun LazyListScope.section(title: Int, list: List<RadioStation>, images: Boolean) {
        if (list.isEmpty()) return
        item(key = "title-$title") { Section(stringResource(title)) }
        items(list, key = { "$title-${it.id}" }) { row(it, images) }
    }

    LazyColumn(contentPadding = padding) {
        if (searching) {
            item(key = "search") { SearchFields(search.filter, model::setFilter, model::search, ::endSearch) }
            search.stations?.let { found -> items(found, key = { it.id }) { row(it, showImage = it.mediaId == currentMediaId) } }
            item(key = "state") {
                Column(Modifier.fillMaxWidth().padding(16.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                    search.error?.let { Text(it.text(), Modifier.semantics { liveRegion = LiveRegionMode.Polite }, color = MaterialTheme.colorScheme.error) }
                    if (search.loading) LoadingIndicator()
                    else if (search.next != null) FilledTonalButton(onClick = model::more) { Text(stringResource(R.string.radio_more)) }
                    else if (search.stations?.isEmpty() == true) Hint(stringResource(R.string.radio_nothing_found))
                }
            }
            return@LazyColumn
        }
        item(key = "actions") {
            Row(Modifier.padding(start = 8.dp, top = 4.dp, bottom = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                FlowRow(Modifier.weight(1f), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button(onClick = { searching = true }) {
                        Icon(Icons.Rounded.Search, null, Modifier.size(18.dp)); Spacer(Modifier.width(6.dp)); Text(stringResource(R.string.radio_search), maxLines = 1)
                    }
                    FilledTonalButton(onClick = { adding = true }) {
                        Icon(Icons.Rounded.Add, null, Modifier.size(18.dp)); Spacer(Modifier.width(6.dp)); Text(stringResource(R.string.radio_add), maxLines = 1)
                    }
                }
                var menu by remember { mutableStateOf(false) }
                Box {
                    IconButton(onClick = { menu = true }) { Icon(Icons.Rounded.MoreVert, stringResource(R.string.more)) }
                    DropdownMenu(menu, { menu = false }) {
                        DropdownMenuItem(text = { Text(stringResource(R.string.radio_import)) }, onClick = { menu = false; importer.launch(arrayOf("*/*")) })
                        DropdownMenuItem(
                            text = { Text(stringResource(R.string.radio_export)) }, enabled = saved.saved.isNotEmpty(),
                            onClick = { menu = false; exportHint = true },
                        )
                    }
                }
            }
        }
        if (busy) item(key = "busy") { Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) { LoadingIndicator() } }
        fun List<RadioStation>.matching() = if (query.isEmpty()) this else filter { it.name.contains(query, true) }
        val favorites = saved.favorites.matching()
        val own = saved.own.filterNot(saved::isFavorite).matching()
        val fromServer = server.filterNot(saved::isFavorite).matching()
        section(R.string.radio_favorites, favorites, images = true)
        section(R.string.radio_own, own, images = false)
        section(R.string.radio_server, fromServer, images = false)
        if (favorites.isEmpty() && own.isEmpty() && fromServer.isEmpty()) item(key = "empty") {
            if (query.isNotEmpty()) NothingFound(query) else Hint(stringResource(R.string.radio_empty))
        }
    }

    if (adding || editing != null) StationDialog(
        editing, busy,
        onSave = { name, address -> model.saveOwn(editing, name, address) { adding = false; editing = null } },
        onDismiss = { adding = false; editing = null },
    )
    deleting?.let { station ->
        AlertDialog(
            onDismissRequest = { deleting = null },
            title = { Text(stringResource(R.string.radio_delete_title)) },
            text = { Text(stringResource(R.string.radio_delete_text, station.name)) },
            confirmButton = { TextButton(onClick = { deleting = null; model.delete(station) }) { Text(stringResource(R.string.radio_delete)) } },
            dismissButton = { TextButton(onClick = { deleting = null }) { Text(stringResource(R.string.cancel)) } },
        )
    }
    if (exportHint) AlertDialog(
        onDismissRequest = { exportHint = false },
        title = { Text(stringResource(R.string.radio_export)) },
        text = { Text(stringResource(R.string.radio_export_hint)) },
        confirmButton = { TextButton(onClick = { exportHint = false; exporter.launch("quavel-radio.m3u") }) { Text(stringResource(R.string.radio_export_go)) } },
        dismissButton = { TextButton(onClick = { exportHint = false }) { Text(stringResource(R.string.cancel)) } },
    )
    entries?.let { ImportDialog(it, saved.saved.mapTo(HashSet()) { s -> s.station.url }, model::import, model::cancelImport) }
}

@Composable
private fun Hint(text: String) = Text(
    text, Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 24.dp).semantics { liveRegion = LiveRegionMode.Polite },
    style = MaterialTheme.typography.bodyLarge, color = MaterialTheme.colorScheme.onSurfaceVariant,
)

@Composable
private fun SearchFields(filter: RadioModel.Filter, onFilter: (RadioModel.Filter) -> Unit, onSearch: () -> Unit, onClose: () -> Unit) {
    val focus = LocalFocusManager.current
    val go = { focus.clearFocus(); onSearch() }
    val keys = KeyboardOptions(imeAction = ImeAction.Search)
    var choosing by rememberSaveable { mutableStateOf(false) }
    Column(Modifier.padding(horizontal = 8.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            OutlinedTextField(
                filter.name, { onFilter(filter.copy(name = it)) }, Modifier.weight(1f), label = { Text(stringResource(R.string.radio_name)) },
                singleLine = true, keyboardOptions = keys, keyboardActions = KeyboardActions { go() }, shape = RoundedCornerShape(20.dp),
            )
            IconButton(onClick = onClose) { Icon(Icons.Rounded.Close, stringResource(R.string.radio_search_close)) }
        }
        OutlinedTextField(
            filter.tag, { onFilter(filter.copy(tag = it)) }, Modifier.fillMaxWidth(), label = { Text(stringResource(R.string.radio_tag)) },
            singleLine = true, keyboardOptions = keys, keyboardActions = KeyboardActions { go() }, shape = RoundedCornerShape(20.dp),
        )
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
            FilledTonalButton(onClick = { choosing = true }, Modifier.weight(1f, fill = false)) {
                Text(if (filter.country.isEmpty()) stringResource(R.string.radio_all_countries) else countryName(filter.country), maxLines = 1, overflow = TextOverflow.Ellipsis)
            }
            Button(onClick = go, enabled = !filter.isEmpty) { Text(stringResource(R.string.search)) }
        }
        Text(stringResource(R.string.radio_search_hint), Modifier.padding(8.dp), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
    }
    if (choosing) CountryDialog(onPick = { choosing = false; onFilter(filter.copy(country = it)) }, onDismiss = { choosing = false })
}

@Composable
private fun countryName(code: String): String = Locale.Builder().setRegion(code).build().getDisplayCountry(LocalConfiguration.current.locales[0])

@Composable
private fun CountryDialog(onPick: (String) -> Unit, onDismiss: () -> Unit) {
    val locale = LocalConfiguration.current.locales[0]
    val countries = remember(locale) {
        Locale.getISOCountries().map { it to Locale.Builder().setRegion(it).build().getDisplayCountry(locale) }
            .sortedWith { a, b -> Collator.getInstance(locale).compare(a.second, b.second) }
    }
    var text by rememberSaveable { mutableStateOf("") }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.radio_country)) },
        text = {
            Column {
                OutlinedTextField(text, { text = it }, Modifier.fillMaxWidth(), singleLine = true, leadingIcon = { Icon(Icons.Rounded.Search, stringResource(R.string.search)) })
                LazyColumn(Modifier.heightIn(max = 320.dp)) {
                    if (text.isBlank()) item { PickRow(stringResource(R.string.radio_all_countries)) { onPick("") } }
                    items(countries.filter { it.second.contains(text.trim(), true) }, key = { it.first }) { (code, name) -> PickRow(name) { onPick(code) } }
                }
            }
        },
        confirmButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.cancel)) } },
    )
}

@Composable
private fun PickRow(text: String, onClick: () -> Unit) =
    Text(text, Modifier.fillMaxWidth().clickable(onClick = onClick).padding(vertical = 14.dp), style = MaterialTheme.typography.bodyLarge)

@Composable
private fun StationRow(
    station: RadioStation, playing: Boolean, favorite: Boolean, showImage: Boolean,
    onClick: () -> Unit, onFavorite: () -> Unit, onEdit: (() -> Unit)?, onDelete: (() -> Unit)?,
) {
    val colors = MaterialTheme.colorScheme
    Row(
        Modifier.fillMaxWidth().clip(RoundedCornerShape(if (playing) 24.dp else 14.dp)).background(if (playing) colors.surfaceContainerHigh else Color.Transparent)
            .clickable(onClick = onClick).padding(start = 12.dp, top = 6.dp, bottom = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (showImage && station.image.isNotEmpty()) ArtworkImage(RadioItems.imageUri(station), Modifier.size(48.dp), RoundedCornerShape(10.dp), sizePx = 144)
        else Surface(shape = RoundedCornerShape(10.dp), color = colors.secondaryContainer, modifier = Modifier.size(48.dp)) {
            Box(contentAlignment = Alignment.Center) { Icon(Icons.Rounded.Radio, null) }
        }
        Spacer(Modifier.width(14.dp))
        Column(Modifier.weight(1f)) {
            Text(
                station.name, maxLines = 1, overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.bodyLarge,
                fontWeight = if (playing) FontWeight.Bold else FontWeight.Medium, color = if (playing) colors.primary else colors.onSurface,
            )
            val quality = listOf(station.codec, if (station.bitrate > 0) stringResource(R.string.quality_kbps, station.bitrate) else "").filter { it.isNotEmpty() }.joinToString(" ")
            val details = (listOf(if (station.country.isEmpty()) "" else countryName(station.country), quality) + station.tags.take(3)).filter { it.isNotBlank() }.joinToString(" · ")
            if (details.isNotEmpty()) Text(details, maxLines = 1, overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.bodySmall, color = colors.onSurfaceVariant)
        }
        IconButton(onClick = onFavorite) {
            Icon(
                if (favorite) Icons.Rounded.Favorite else Icons.Rounded.FavoriteBorder,
                stringResource(if (favorite) R.string.favorite_remove else R.string.favorite_add), tint = if (favorite) colors.primary else colors.onSurfaceVariant,
            )
        }
        if (onEdit != null && onDelete != null) Box {
            var menu by remember { mutableStateOf(false) }
            IconButton(onClick = { menu = true }) { Icon(Icons.Rounded.MoreVert, stringResource(R.string.more)) }
            DropdownMenu(menu, { menu = false }) {
                DropdownMenuItem(text = { Text(stringResource(R.string.radio_edit)) }, onClick = { menu = false; onEdit() })
                DropdownMenuItem(text = { Text(stringResource(R.string.radio_delete)) }, onClick = { menu = false; onDelete() })
            }
        }
    }
}

/** Name und Adresse eines eigenen Senders. Fehler erscheinen als Meldung, die Eingabe bleibt stehen. */
@Composable
private fun StationDialog(station: RadioStation?, busy: Boolean, onSave: (String, String) -> Unit, onDismiss: () -> Unit) {
    var name by rememberSaveable { mutableStateOf(station?.name.orEmpty()) }
    // Nicht über das Beenden hinaus merken: Die Adresse kann einen Zugangsschlüssel enthalten.
    var address by remember { mutableStateOf(station?.url.orEmpty()) }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(if (station == null) R.string.radio_add else R.string.radio_edit)) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedTextField(name, { name = it }, label = { Text(stringResource(R.string.radio_name)) }, singleLine = true)
                OutlinedTextField(
                    address, { address = it }, label = { Text(stringResource(R.string.radio_address)) }, singleLine = true,
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri, autoCorrectEnabled = false),
                )
                Text(stringResource(R.string.radio_address_hint), style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
        },
        confirmButton = { TextButton(onClick = { onSave(name, address) }, enabled = !busy && address.isNotBlank()) { Text(stringResource(R.string.save)) } },
        dismissButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.cancel)) } },
    )
}

/** Sender einer Datei zum Ankreuzen; schon vorhandene sind nicht vorgewählt. */
@Composable
private fun ImportDialog(entries: List<StationFile.Entry>, known: Set<String>, onImport: (List<StationFile.Entry>) -> Unit, onDismiss: () -> Unit) {
    var chosen by remember(entries) { mutableStateOf(entries.indices.filterTo(HashSet()) { entries[it].address.url !in known }.toSet()) }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.radio_import_title)) },
        text = {
            Column {
                TextButton(onClick = { chosen = if (chosen.size == entries.size) emptySet() else entries.indices.toSet() }) {
                    Text(stringResource(if (chosen.size == entries.size) R.string.radio_choose_none else R.string.radio_choose_all))
                }
                LazyColumn(Modifier.heightIn(max = 360.dp)) {
                    items(entries.size) { i ->
                        val on = i in chosen
                        Row(
                            Modifier.fillMaxWidth().toggleable(on, role = Role.Checkbox) { chosen = if (it) chosen + i else chosen - i }.padding(vertical = 8.dp),
                            horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Checkbox(on, null)
                            Column {
                                Text(entries[i].name.ifEmpty { entries[i].address.host }, maxLines = 1, overflow = TextOverflow.Ellipsis)
                                if (entries[i].address.url in known) Text(stringResource(R.string.radio_import_exists), style = MaterialTheme.typography.bodySmall)
                            }
                        }
                    }
                }
            }
        },
        confirmButton = { TextButton(onClick = { onImport(chosen.sorted().map(entries::get)) }, enabled = chosen.isNotEmpty()) { Text(stringResource(R.string.radio_import_go, chosen.size)) } },
        dismissButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.cancel)) } },
    )
}

/** Statt der Fortschrittsleiste: Ein Sender hat keine Länge. */
@Composable
fun LiveLabel(state: PlayerState, modifier: Modifier = Modifier) {
    val live = state.isPlaying && !state.isBuffering
    val text = stringResource(if (state.isBuffering) R.string.radio_connecting else if (live) R.string.radio_live else R.string.radio_stopped)
    Row(modifier, horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.size(8.dp).clip(RoundedCornerShape(4.dp)).background(if (live) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.outline))
        Text(text, style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
    }
}
