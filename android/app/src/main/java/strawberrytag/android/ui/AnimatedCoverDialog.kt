package strawberrytag.android.ui

import androidx.compose.foundation.layout.Column
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment

/** Fragt, bevor ein animiertes Cover in M4A-Dateien seine Animation verliert. */
@Composable
fun AnimatedCoverDialog(canSkip: Boolean, onStill: () -> Unit, onSkip: () -> Unit, onCancel: () -> Unit) {
    AlertDialog(
        onDismissRequest = onCancel,
        title = { Text("Animiertes Cover") },
        text = { Text("M4A-Dateien können als animiertes Cover nur GIF und PNG enthalten. Dieses Bild lässt sich dort nur als Standbild (JPEG) einbetten.") },
        confirmButton = {
            Column(horizontalAlignment = Alignment.End) {
                TextButton(onClick = onStill) { Text("Als Standbild einbetten") }
                if (canSkip) TextButton(onClick = onSkip) { Text("M4A-Dateien auslassen") }
                TextButton(onClick = onCancel) { Text("Abbrechen") }
            }
        },
    )
}
