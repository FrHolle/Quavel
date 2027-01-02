package strawberrytag.android.playback

import androidx.annotation.OptIn
import androidx.media3.common.PlaybackException
import androidx.media3.common.Player
import androidx.media3.common.util.UnstableApi
import java.lang.reflect.InvocationTargetException
import java.lang.reflect.Proxy

/** Nur Art und Nummer des Fehlers; Meldung und Ursache können Adressen und Pfade enthalten. */
@OptIn(UnstableApi::class)
internal fun withoutDetails(error: PlaybackException) = PlaybackException(error.errorCodeName, null, error.errorCode)

/** Reicht alle Meldungen an [listener] weiter, Fehler ohne Einzelheiten und erlaubte Befehle durch [commands]. */
internal fun withCleanErrors(listener: Player.Listener, commands: (Player.Commands) -> Player.Commands = { it }): Player.Listener =
    forwarding(Player.Listener::class.java, listener) { if (it is PlaybackException) withoutDetails(it) else if (it is Player.Commands) commands(it) else it }

/**
 * Reicht alle Aufrufe an [target] weiter, jedes Argument vorher durch [change].
 * Als Proxy, weil Kotlins `by` die vorbelegten Methoden einer Java-Schnittstelle nicht weiterreicht.
 */
internal fun <T : Any> forwarding(type: Class<T>, target: T, change: (Any?) -> Any?): T = type.cast(
    Proxy.newProxyInstance(type.classLoader, arrayOf(type)) { proxy, method, args ->
        if (method.name == "equals" && args?.size == 1) proxy === args[0]
        else try {
            method.invoke(target, *Array(args?.size ?: 0) { change(args!![it]) })
        } catch (e: InvocationTargetException) {
            throw e.targetException
        }
    },
)!!
