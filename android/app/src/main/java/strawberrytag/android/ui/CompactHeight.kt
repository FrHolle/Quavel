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

/** Ab dieser Breite passen zwei Bereiche nebeneinander; ein schmales geteiltes Fenster ist zwar flach, aber nicht breit genug. */
private const val WIDE_WINDOW_DP = 600f

fun isWideWindow(widthPx: Int, density: Float): Boolean = widthPx / density >= WIDE_WINDOW_DP

@Composable
fun rememberWideWindow(): Boolean = isWideWindow(LocalWindowInfo.current.containerSize.width, LocalDensity.current.density)
