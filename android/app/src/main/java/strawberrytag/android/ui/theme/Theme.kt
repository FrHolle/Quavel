package strawberrytag.android.ui.theme

import android.app.UiModeManager
import android.content.Context
import android.graphics.Bitmap
import android.os.Build
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.material3.ColorScheme
import androidx.compose.material3.MaterialExpressiveTheme
import androidx.compose.material3.MotionScheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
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

/** Hell, dunkel oder wie das System. */
enum class ThemeMode(val key: String) {
    System("system"), Light("light"), Dark("dark");

    /** Für Android selbst, damit auch der Startbildschirm der App dazu passt (ab Android 12). */
    fun applyToSystem(context: Context) {
        if (Build.VERSION.SDK_INT < 31) return
        context.getSystemService(UiModeManager::class.java).setApplicationNightMode(
            when (this) {
                System -> UiModeManager.MODE_NIGHT_AUTO
                Light -> UiModeManager.MODE_NIGHT_NO
                Dark -> UiModeManager.MODE_NIGHT_YES
            },
        )
    }

    companion object {
        fun stored(key: String?): ThemeMode = entries.firstOrNull { it.key == key } ?: System
    }
}

/** Ob die Oberfläche dunkel ist. */
@Composable
fun ThemeMode.isDark(): Boolean = when (this) {
    ThemeMode.System -> isSystemInDarkTheme()
    ThemeMode.Light -> false
    ThemeMode.Dark -> true
}

/** Helles Farbschema aus einer Grundfarbe. Kräftige Farben werden so weit abgedunkelt, dass Text darin lesbar ist, auch bei Gelb. */
fun lightSchemeFrom(seed: Color): ColorScheme {
    val hsl = FloatArray(3)
    ColorUtils.colorToHSL(seed.toArgb(), hsl)
    fun tone(l: Float, s: Float = hsl[1]) = Color(ColorUtils.HSLToColor(floatArrayOf(hsl[0], s.coerceIn(0f, 1f), l)))
    val sat = hsl[1].coerceIn(0.35f, 0.85f)
    val highest = tone(0.86f, sat * 0.35f)
    fun readable(start: Float, s: Float): Color {
        var l = start
        while (l > 0.1f && ColorUtils.calculateContrast(tone(l, s).toArgb(), highest.toArgb()) < 4.5) l -= 0.02f
        return tone(l, s)
    }
    return lightColorScheme(
        primary = readable(0.42f, sat),
        onPrimary = Color.White,
        primaryContainer = tone(0.86f, sat),
        onPrimaryContainer = tone(0.14f, sat),
        inversePrimary = tone(0.75f, sat),
        secondary = readable(0.40f, sat * 0.5f),
        onSecondary = Color.White,
        secondaryContainer = tone(0.86f, sat * 0.6f),
        onSecondaryContainer = tone(0.14f, sat * 0.5f),
        tertiary = Color(0xFF256B31),
        onTertiary = Color.White,
        background = tone(0.975f, sat * 0.5f),
        onBackground = tone(0.10f, 0.15f),
        surface = tone(0.975f, sat * 0.5f),
        onSurface = tone(0.10f, 0.15f),
        surfaceVariant = tone(0.88f, sat * 0.35f),
        onSurfaceVariant = tone(0.28f, 0.12f),
        surfaceTint = readable(0.42f, sat),
        surfaceBright = tone(0.985f, sat * 0.5f),
        surfaceDim = tone(0.86f, sat * 0.35f),
        surfaceContainerLowest = Color.White,
        surfaceContainerLow = tone(0.955f, sat * 0.4f),
        surfaceContainer = tone(0.935f, sat * 0.4f),
        surfaceContainerHigh = tone(0.91f, sat * 0.38f),
        surfaceContainerHighest = highest,
        inverseSurface = tone(0.18f, 0.12f),
        inverseOnSurface = tone(0.95f, 0.1f),
        outline = tone(0.45f, 0.12f),
        outlineVariant = tone(0.78f, 0.15f),
    )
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
fun StrawberryTheme(seed: Color?, dark: Boolean, content: @Composable () -> Unit) {
    val scheme = (if (dark) schemeFrom(seed ?: Strawberry) else lightSchemeFrom(seed ?: Strawberry)).animated()
    MaterialExpressiveTheme(colorScheme = scheme, motionScheme = MotionScheme.expressive(), typography = AppTypography, content = content)
}

fun Color.mix(other: Color, f: Float) = lerp(this, other, f)
val InkColor = Ink
