package strawberrytag.android.ui

import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.size
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.StarHalf
import androidx.compose.material.icons.rounded.Star
import androidx.compose.material.icons.rounded.StarBorder
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import java.text.NumberFormat
import kotlin.math.roundToInt
import strawberrytag.android.R

private const val STARS = 5

/** Bewertung 0 bis 1 in halben Sternen, 0 bis 10; am Desktop gibt es auch halbe. */
internal fun halfStars(rating: Double): Int = (rating * STARS * 2).roundToInt().coerceIn(0, STARS * 2)

/** Bewertung nach dem Antippen von Stern [star] (1 bis 5); der schon gewählte nimmt sie weg. */
internal fun ratingAfterTap(rating: Double, star: Int): Double = if (halfStars(rating) == star * 2) 0.0 else star.toDouble() / STARS

/** Fünf Sterne zum Antippen. */
@Composable
fun RatingStars(rating: Double, onRate: (Double) -> Unit, modifier: Modifier = Modifier, starSize: Dp = 26.dp) {
    val half = halfStars(rating)
    Row(modifier, verticalAlignment = Alignment.CenterVertically) {
        for (star in 1..STARS) {
            val name = pluralStringResource(R.plurals.rating_stars, star, star)
            IconButton(onClick = { onRate(ratingAfterTap(rating, star)) }, Modifier.semantics { contentDescription = name; selected = half == star * 2 }) {
                Icon(
                    when {
                        half >= star * 2 -> Icons.Rounded.Star
                        half == star * 2 - 1 -> Icons.AutoMirrored.Rounded.StarHalf
                        else -> Icons.Rounded.StarBorder
                    },
                    null, Modifier.size(starSize),
                    tint = if (half >= star * 2 - 1) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }
    }
}

/** Kleine Anzeige in Listen, nichts bei einem Titel ohne Bewertung. */
@Composable
fun RatingMark(rating: Double, modifier: Modifier = Modifier) {
    val half = halfStars(rating)
    if (half == 0) return
    val number = NumberFormat.getInstance().format(half / 2.0)
    val text = stringResource(R.string.rating_of_five, number)
    Row(modifier.clearAndSetSemantics { contentDescription = text }, verticalAlignment = Alignment.CenterVertically) {
        Text(number, style = MaterialTheme.typography.labelSmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        Icon(Icons.Rounded.Star, null, Modifier.size(14.dp), tint = MaterialTheme.colorScheme.primary)
    }
}

/** Bewertet mehrere Titel auf einmal. [rating] ist die gemeinsame Bewertung, sonst 0. */
@Composable
fun RatingDialog(count: Int, rating: Double, onRate: (Double) -> Unit, onDismiss: () -> Unit) = AlertDialog(
    onDismissRequest = onDismiss,
    title = { Text(pluralStringResource(R.plurals.rate_songs, count, count)) },
    text = { RatingStars(rating, { onRate(it); onDismiss() }) },
    confirmButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.cancel)) } },
    dismissButton = { TextButton(onClick = { onRate(0.0); onDismiss() }) { Text(stringResource(R.string.rating_remove)) } },
)
