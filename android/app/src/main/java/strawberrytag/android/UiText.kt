package strawberrytag.android

import android.content.res.Resources
import androidx.annotation.PluralsRes
import androidx.annotation.StringRes
import androidx.compose.runtime.Composable
import androidx.compose.ui.platform.LocalResources
import java.io.IOException

/**
 * Text für die Oberfläche, der erst beim Anzeigen in der eingestellten Sprache entsteht.
 * So melden auch Klassen ohne Zugriff auf Ressourcen, was passiert ist.
 */
sealed interface UiText {
    fun resolve(resources: Resources): String

    /** Fertiger Text, etwa die Meldung einer Bibliothek oder des Systems. */
    data class Raw(val value: String) : UiText {
        override fun resolve(resources: Resources) = value
    }

    /** Text aus den Ressourcen; [args] dürfen selbst [UiText] sein. */
    data class Res(@get:StringRes val id: Int, val args: List<Any> = emptyList()) : UiText {
        constructor(@StringRes id: Int, vararg args: Any) : this(id, args.toList())

        override fun resolve(resources: Resources): String =
            if (args.isEmpty()) resources.getString(id) else resources.getString(id, *args.resolved(resources))
    }

    /** Text mit einer Anzahl, die auch der erste Platzhalter ist. */
    data class Count(@get:PluralsRes val id: Int, val count: Int) : UiText {
        override fun resolve(resources: Resources) = resources.getQuantityString(id, count, count)
    }

    /** Mehrere Meldungen, je eine Zeile. */
    data class Lines(val lines: List<UiText>) : UiText {
        override fun resolve(resources: Resources) = lines.joinToString("\n") { it.resolve(resources) }
    }
}

private fun List<Any>.resolved(resources: Resources): Array<Any> = map { if (it is UiText) it.resolve(resources) else it }.toTypedArray()

@Composable
fun UiText.text(): String = resolve(LocalResources.current)

/** Ausnahme mit einer Meldung für die Oberfläche. */
interface HasUiText {
    val text: UiText
}

open class TextException(final override val text: UiText) : Exception(), HasUiText {
    constructor(@StringRes id: Int, vararg args: Any) : this(UiText.Res(id, args.toList()))
}

class TextIOException(@StringRes id: Int, vararg args: Any) : IOException(), HasUiText {
    override val text: UiText = UiText.Res(id, args.toList())
}

/** Meldung eines Fehlers: die eigene, sonst die des Systems. */
fun Throwable.uiText(): UiText = (this as? HasUiText)?.text ?: UiText.Raw(message ?: javaClass.simpleName)
