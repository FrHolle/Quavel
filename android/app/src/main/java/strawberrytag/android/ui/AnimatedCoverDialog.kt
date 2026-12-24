package strawberrytag.android.ui

import androidx.compose.foundation.layout.Column
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.res.stringResource
import strawberrytag.android.R

/** Fragt, bevor ein animiertes Cover in M4A-Dateien seine Animation verliert. */
@Composable
fun AnimatedCoverDialog(canSkip: Boolean, onStill: () -> Unit, onSkip: () -> Unit, onCancel: () -> Unit) {
    AlertDialog(
        onDismissRequest = onCancel,
        title = { Text(stringResource(R.string.animated_cover)) },
        text = { Text(stringResource(R.string.animated_cover_text)) },
        confirmButton = {
            Column(horizontalAlignment = Alignment.End) {
                TextButton(onClick = onStill) { Text(stringResource(R.string.embed_still)) }
                if (canSkip) TextButton(onClick = onSkip) { Text(stringResource(R.string.skip_m4a)) }
                TextButton(onClick = onCancel) { Text(stringResource(R.string.cancel)) }
            }
        },
    )
}
