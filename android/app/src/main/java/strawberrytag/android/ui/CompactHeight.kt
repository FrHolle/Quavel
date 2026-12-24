package strawberrytag.android.ui

import androidx.compose.runtime.Composable
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalWindowInfo

/** Unter dieser Höhe (Handy im Querformat, kleines geteiltes Fenster) gilt die flache Anordnung. */
private const val COMPACT_HEIGHT_DP = 480f

fun isCompactHeight(heightPx: Int, density: Float): Boolean = heightPx > 0 && heightPx / density < COMPACT_HEIGHT_DP

/** Wenig Höhe: Navigation an der Seite, flacher Miniplayer, Cover neben dem Text. */
@Composable
fun rememberCompactHeight(): Boolean = isCompactHeight(LocalWindowInfo.current.containerSize.height, LocalDensity.current.density)
