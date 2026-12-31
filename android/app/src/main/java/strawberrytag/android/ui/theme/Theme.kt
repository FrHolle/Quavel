package strawberrytag.android.ui.theme

import android.graphics.Bitmap
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.tween
import androidx.compose.material3.ColorScheme
import androidx.compose.material3.MaterialExpressiveTheme
import androidx.compose.material3.MotionScheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp
import androidx.core.graphics.ColorUtils
import androidx.palette.graphics.Palette

val Strawberry = Color(0xFFE0384E)
val Leaf = Color(0xFF3FA34D)
private val Ink = Color(0xFF1A1012)

/** Farbe aus dem Cover, wie bei modernen Playern: die lebhafteste, sonst die vorherrschende Farbe. */
fun seedFromCover(bitmap: Bitmap?): Color? {
    bitmap ?: return null
    val p = Palette.from(bitmap).maximumColorCount(16).generate()
    val swatch = p.vibrantSwatch ?: p.lightVibrantSwatch ?: p.dominantSwatch ?: return null
    return Color(swatch.rgb)
}

/** Dunkles Farbschema aus einer Grundfarbe; Helligkeit wird angeglichen, damit Text lesbar bleibt. */
fun schemeFrom(seed: Color): ColorScheme {
    val hsl = FloatArray(3)
    ColorUtils.colorToHSL(seed.toArgb(), hsl)
    fun tone(l: Float, s: Float = hsl[1]) = Color(ColorUtils.HSLToColor(floatArrayOf(hsl[0], s.coerceIn(0f, 1f), l)))
    val sat = hsl[1].coerceAtLeast(0.35f)
    return darkColorScheme(
        primary = tone(0.72f, sat),
        onPrimary = tone(0.12f, sat),
        primaryContainer = tone(0.28f, sat),
        onPrimaryContainer = tone(0.90f, sat),
        secondary = tone(0.70f, sat * 0.5f),
        onSecondary = tone(0.12f),
        secondaryContainer = tone(0.24f, sat * 0.45f),
        onSecondaryContainer = tone(0.90f, sat * 0.4f),
        tertiary = Leaf,
        background = tone(0.07f, sat * 0.35f),
        onBackground = tone(0.92f, 0.1f),
        surface = tone(0.08f, sat * 0.35f),
        onSurface = tone(0.92f, 0.1f),
        surfaceVariant = tone(0.18f, sat * 0.3f),
        onSurfaceVariant = tone(0.78f, 0.15f),
        surfaceContainer = tone(0.12f, sat * 0.3f),
        surfaceContainerHigh = tone(0.15f, sat * 0.3f),
        surfaceContainerHighest = tone(0.19f, sat * 0.3f),
        surfaceContainerLow = tone(0.10f, sat * 0.3f),
        outline = tone(0.45f, 0.15f),
        outlineVariant = tone(0.28f, 0.15f),
    )
}

@Composable
private fun ColorScheme.animated(): ColorScheme {
    val spec = tween<Color>(700)
    val primary by animateColorAsState(primary, spec, label = "primary")
    val primaryContainer by animateColorAsState(primaryContainer, spec, label = "pc")
    val secondaryContainer by animateColorAsState(secondaryContainer, spec, label = "sc")
    val background by animateColorAsState(background, spec, label = "bg")
    val surface by animateColorAsState(surface, spec, label = "surface")
    val surfaceContainer by animateColorAsState(surfaceContainer, spec, label = "scont")
    val surfaceContainerHigh by animateColorAsState(surfaceContainerHigh, spec, label = "scontH")
    val surfaceVariant by animateColorAsState(surfaceVariant, spec, label = "sv")
    return copy(
        primary = primary, primaryContainer = primaryContainer, secondaryContainer = secondaryContainer,
        background = background, surface = surface, surfaceContainer = surfaceContainer,
        surfaceContainerHigh = surfaceContainerHigh, surfaceVariant = surfaceVariant,
    )
}

private val AppTypography = Typography().let { t ->
    t.copy(
        displaySmall = t.displaySmall.copy(fontWeight = FontWeight.Bold),
        headlineSmall = t.headlineSmall.copy(fontWeight = FontWeight.Bold, letterSpacing = (-0.3).sp),
        titleLarge = t.titleLarge.copy(fontWeight = FontWeight.SemiBold),
        labelLarge = TextStyle(fontWeight = FontWeight.SemiBold, fontSize = 14.sp),
    )
}

@Composable
fun StrawberryTheme(seed: Color?, content: @Composable () -> Unit) {
    val scheme = schemeFrom(seed ?: Strawberry).animated()
    MaterialExpressiveTheme(colorScheme = scheme, motionScheme = MotionScheme.expressive(), typography = AppTypography, content = content)
}

fun Color.mix(other: Color, f: Float) = lerp(this, other, f)
val InkColor = Ink
