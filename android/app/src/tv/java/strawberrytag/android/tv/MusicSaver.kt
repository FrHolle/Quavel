package strawberrytag.android.tv

import android.content.Context
import androidx.compose.animation.Crossfade
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.wrapContentHeight
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.edit
import kotlinx.coroutines.delay
import strawberrytag.android.analyzer.AnalyzerStyle
import strawberrytag.android.ui.AnalyzerOverlay

/** Was der Schoner vom Player braucht. */
data class SaverState(val title: String = "", val artist: String = "", val playing: Boolean = false)

/** Arten für Schoner und normalen Bildschirm. Drei kommen vom Analyzer im Cover, der Kamin ([analyzer] ist null) zeichnet sich selbst. */
enum class SaverStyle(val key: String, val analyzer: AnalyzerStyle?) {
    Bars("bars", AnalyzerStyle.Bars), Boom("boom", AnalyzerStyle.Boom), Turbine("turbine", AnalyzerStyle.Turbine), Fireplace("fireplace", null)
}

object SaverStyles {
    val all = SaverStyle.entries

    fun load(context: Context): SaverStyle = prefs(context).getString("style", null).let { key -> all.firstOrNull { it.key == key } } ?: all.first()

    fun save(context: Context, style: SaverStyle) = prefs(context).edit { putString("style", style.key) }

    fun next(style: SaverStyle, step: Int): SaverStyle = all[Math.floorMod(all.indexOf(style) + step, all.size)]

    private fun prefs(context: Context) = context.getSharedPreferences("tv_saver", Context.MODE_PRIVATE)
}

/** Anteil am Bildschirm, den die Ausschläge höchstens füllen. */
private const val FILL = 0.62f

/** [AnalyzerOverlay] nutzt ein Fünftel seiner Höhe; die Fläche ist deshalb höher als der Bildschirm und steht unten an. */
private const val OVERLAY_PART = 0.2f

/** So lange steht der Titel an einer Stelle, damit sich nichts einbrennt. */
private const val MOVE_MS = 20_000L

private val places = listOf(Alignment.TopStart, Alignment.TopCenter, Alignment.TopEnd)

/** Analyzer im normalen Bildschirm, neben dem laufenden Titel. */
@Composable
fun AnalyzerPanel(style: SaverStyle, playing: Boolean) = MaterialTheme(colorScheme = darkColorScheme()) {
    if (style.analyzer == null) FlamePanel(playing) else FullAnalyzer(style.analyzer, playing, fill = 0.85f)
}

/** Füllt den Platz bis zum Anteil [fill] statt nur das untere Fünftel eines Covers. */
@Composable
private fun FullAnalyzer(style: AnalyzerStyle, playing: Boolean, fill: Float) = BoxWithConstraints(Modifier.fillMaxSize().clipToBounds()) {
    AnalyzerOverlay(
        style, playing, round = false,
        Modifier.fillMaxSize().wrapContentHeight(Alignment.Bottom, unbounded = true).fillMaxWidth().height(maxHeight * (fill / OVERLAY_PART)),
    )
}

@Composable
fun MusicSaver(style: SaverStyle, state: SaverState) {
    MaterialTheme(colorScheme = darkColorScheme()) {
        Box(Modifier.fillMaxSize().background(Color.Black)) {
            var place by remember { mutableIntStateOf(0) }
            if (style.analyzer == null) Fireplace(state.playing, place) else FullAnalyzer(style.analyzer, state.playing, FILL)
            LaunchedEffect(Unit) {
                while (true) {
                    delay(MOVE_MS)
                    place = (place + 1) % places.size
                }
            }
            Crossfade(place to state, label = "Titel") { (at, shown) ->
                Box(Modifier.fillMaxSize().padding(horizontal = 48.dp, vertical = 32.dp)) {
                    Column(Modifier.align(places[at])) {
                        Text(shown.title, color = Color.White.copy(alpha = 0.7f), fontSize = 24.sp, maxLines = 1)
                        Text(shown.artist, color = Color.White.copy(alpha = 0.5f), fontSize = 18.sp, maxLines = 1)
                    }
                }
            }
        }
    }
}
