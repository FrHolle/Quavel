@file:OptIn(ExperimentalMaterial3ExpressiveApi::class)

package strawberrytag.android.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.material3.ButtonColors
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ButtonGroupDefaults
import androidx.compose.material3.ExperimentalMaterial3ExpressiveApi
import androidx.compose.material3.IconButtonDefaults
import androidx.compose.material3.ListItemDefaults
import androidx.compose.material3.LoadingIndicatorDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.SegmentedListItem
import androidx.compose.material3.Text
import androidx.compose.material3.ToggleButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.semantics.ProgressBarRangeInfo
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.progressBarRangeInfo
import androidx.compose.ui.semantics.role
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp

// Bausteine von Material 3 Expressive. Die Knöpfe heißen wie in Material, ändern beim Drücken aber ihre Form.

@Composable
fun Button(
    onClick: () -> Unit, modifier: Modifier = Modifier, enabled: Boolean = true, colors: ButtonColors = ButtonDefaults.buttonColors(),
    contentPadding: PaddingValues = ButtonDefaults.ContentPadding, content: @Composable RowScope.() -> Unit,
) = androidx.compose.material3.Button(onClick, ButtonDefaults.shapes(), modifier, enabled, colors, contentPadding = contentPadding, content = content)

@Composable
fun FilledTonalButton(onClick: () -> Unit, modifier: Modifier = Modifier, enabled: Boolean = true, content: @Composable RowScope.() -> Unit) =
    androidx.compose.material3.FilledTonalButton(onClick, ButtonDefaults.shapes(), modifier, enabled, contentPadding = ButtonDefaults.ContentPadding, content = content)

@Composable
fun OutlinedButton(onClick: () -> Unit, modifier: Modifier = Modifier, enabled: Boolean = true, content: @Composable RowScope.() -> Unit) =
    androidx.compose.material3.OutlinedButton(onClick, ButtonDefaults.shapes(), modifier, enabled, contentPadding = ButtonDefaults.ContentPadding, content = content)

@Composable
fun TextButton(onClick: () -> Unit, modifier: Modifier = Modifier, enabled: Boolean = true, content: @Composable RowScope.() -> Unit) =
    androidx.compose.material3.TextButton(onClick, ButtonDefaults.shapes(), modifier, enabled, contentPadding = ButtonDefaults.TextButtonContentPadding, content = content)

@Composable
fun IconButton(onClick: () -> Unit, modifier: Modifier = Modifier, enabled: Boolean = true, content: @Composable () -> Unit) =
    androidx.compose.material3.IconButton(onClick, IconButtonDefaults.shapes(), modifier, enabled, content = content)

/** Ladeanzeige mit wechselnder Form, bei „Animationen entfernen“ ein stehendes Zeichen. */
@Composable
fun LoadingIndicator(modifier: Modifier = Modifier, color: Color = LoadingIndicatorDefaults.indicatorColor) {
    if (rememberSystemAnimations()) androidx.compose.material3.LoadingIndicator(modifier, color)
    else androidx.compose.material3.LoadingIndicator({ 1f }, modifier.clearAndSetSemantics { progressBarRangeInfo = ProgressBarRangeInfo.Indeterminate }, color)
}

/** Verbundene Knöpfe, von denen genau einer gewählt ist. */
@Composable
fun <T> ConnectedChoice(options: List<T>, selected: T, onSelect: (T) -> Unit, modifier: Modifier = Modifier, label: @Composable (T) -> String) {
    Row(modifier.selectableGroup(), horizontalArrangement = Arrangement.spacedBy(ButtonGroupDefaults.ConnectedSpaceBetween)) {
        options.forEachIndexed { i, option ->
            ToggleButton(
                checked = option == selected,
                onCheckedChange = { onSelect(option) },
                modifier = Modifier.semantics { role = Role.RadioButton },
                shapes = when (i) {
                    0 -> ButtonGroupDefaults.connectedLeadingButtonShapes()
                    options.lastIndex -> ButtonGroupDefaults.connectedTrailingButtonShapes()
                    else -> ButtonGroupDefaults.connectedMiddleButtonShapes()
                },
            ) { Text(label(option), maxLines = 1) }
        }
    }
}

/** Zeile Nummer [index] einer zusammenhängenden Gruppe aus [count] Zeilen, wie in den Einstellungen. */
@Composable
fun GroupedRow(
    title: String,
    description: String?,
    index: Int = 0,
    count: Int = 1,
    onClick: (() -> Unit)? = null,
    leading: @Composable (() -> Unit)? = null,
    trailing: @Composable (() -> Unit)? = null,
) {
    val modifier = Modifier.padding(start = 16.dp, end = 16.dp, top = if (index == 0) 4.dp else ListItemDefaults.SegmentedGap)
    val shapes = ListItemDefaults.segmentedShapes(index, count)
    val supporting: @Composable (() -> Unit)? = description?.let { { Text(it) } }
    val colors = ListItemDefaults.segmentedColors(containerColor = MaterialTheme.colorScheme.surfaceContainerHigh)
    if (onClick == null) SegmentedListItem(shapes, modifier, colors = colors, leadingContent = leading, trailingContent = trailing, supportingContent = supporting) { Text(title) }
    else SegmentedListItem(onClick, shapes, modifier, colors = colors, leadingContent = leading, trailingContent = trailing, supportingContent = supporting) { Text(title) }
}
