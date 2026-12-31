package strawberrytag.android.playback

import android.content.Context
import android.content.pm.ApplicationInfo
import android.content.pm.PackageManager
import android.os.Process
import androidx.annotation.OptIn
import androidx.media3.common.Player
import androidx.media3.common.util.UnstableApi
import androidx.media3.session.MediaSession
import androidx.media3.session.SessionCommand
import androidx.media3.session.SessionCommands

/**
 * Der Dienst ist exportiert, damit Systemsteuerung, Sperrbildschirm, Bluetooth und Auto ihn erreichen.
 * Andere Apps, die das System nicht als vertrauenswürdig einstuft, dürfen nur steuern
 * (Abspielen, Pause, Springen) und den laufenden Titel sehen, aber weder Bibliothek und Warteschlange lesen
 * noch Titel hinzufügen oder ersetzen, und keine Einstellungen wie Geschwindigkeit oder Lautstärke ändern.
 */
@OptIn(UnstableApi::class)
internal object ForeignControllers {
    fun connect(context: Context, session: MediaSession, controller: MediaSession.ControllerInfo): MediaSession.ConnectionResult {
        if (isOwn(controller) || isAndroidAuto(context, controller) || (controller.isTrusted && isSystem(context, controller))) {
            return MediaSession.ConnectionResult.AcceptedResultBuilder(session).setAvailableSessionCommands(FULL_SESSION_COMMANDS).build()
        }
        // Vertraut sind auch Apps mit Zugriff auf Benachrichtigungen; sie steuern alles, brauchen aber die Bibliothek nicht.
        if (controller.isTrusted) {
            return MediaSession.ConnectionResult.AcceptedResultBuilder(session)
                .setAvailableSessionCommands(
                    MediaSession.ConnectionResult.DEFAULT_SESSION_COMMANDS.buildUpon().add(SessionCommand.COMMAND_CODE_LIBRARY_GET_LIBRARY_ROOT).build(),
                )
                .build()
        }
        return MediaSession.ConnectionResult.AcceptedResultBuilder(session)
            .setAvailablePlayerCommands(FOREIGN_COMMANDS)
            .setAvailableSessionCommands(FOREIGN_SESSION_COMMANDS)
            .build()
    }

    /** Die App selbst, am Prozess erkannt statt am gemeldeten Namen. */
    fun isOwn(controller: MediaSession.ControllerInfo): Boolean = controller.uid == Process.myUid()

    /** Teile von Android wie Bluetooth, das die Bibliothek an Autoradios weitergibt, und mitgelieferte Apps. */
    private fun isSystem(context: Context, controller: MediaSession.ControllerInfo): Boolean =
        controller.uid in 0 until Process.FIRST_APPLICATION_UID || runCatching {
            context.packageManager.getApplicationInfo(controller.packageName, 0).let { it.uid == controller.uid && it.flags and ApplicationInfo.FLAG_SYSTEM != 0 }
        }.getOrDefault(false)

    /** Die echte Android-Auto-App: Der Paketname allein genügt nicht, er muss zum Prozess und zur Signatur von Google passen. */
    fun isAndroidAuto(context: Context, controller: MediaSession.ControllerInfo): Boolean {
        if (controller.packageName != ANDROID_AUTO) return false
        val packages = context.packageManager
        return packages.getPackagesForUid(controller.uid)?.contains(ANDROID_AUTO) == true &&
            ANDROID_AUTO_KEYS.any { packages.hasSigningCertificate(ANDROID_AUTO, it, PackageManager.CERT_INPUT_SHA256) }
    }

    const val ANDROID_AUTO = "com.google.android.projection.gearhead"

    /** SHA-256 der beiden Veröffentlichungsschlüssel, wie in Googles Beispiel-App UAMP (`allowed_media_browser_callers.xml`). */
    private val ANDROID_AUTO_KEYS = listOf(
        "fdb00c43dbde8b51cb312aa81d3b5fa17713adb94b28f598d77f8eb89daceedf",
        "1ca8dcc0bed3cbd872d2cb791200c0292ca9975768a82d676b8b424fb65b5295",
    ).map { hex -> hex.chunked(2).map { it.toInt(16).toByte() }.toByteArray() }

    /** Alles außer der Suche: Es gibt sie noch nicht, und Android Auto zeigt sonst einen Suchknopf, der nie etwas findet. */
    private val FULL_SESSION_COMMANDS = MediaSession.ConnectionResult.DEFAULT_SESSION_AND_LIBRARY_COMMANDS.buildUpon()
        .remove(SessionCommand.COMMAND_CODE_LIBRARY_SEARCH)
        .remove(SessionCommand.COMMAND_CODE_LIBRARY_GET_SEARCH_RESULT)
        .build()

    /**
     * Ohne die Wurzel des Menüs weist Media3 jede Verbindung über den `MediaBrowser` ab, auch die von Quavel Noten.
     * Die Wurzel verrät nichts; Ordner, Einträge und Suche bleiben gesperrt.
     */
    private val FOREIGN_SESSION_COMMANDS = SessionCommands.Builder().add(SessionCommand.COMMAND_CODE_LIBRARY_GET_LIBRARY_ROOT).build()

    /** Aufgezählt, was erlaubt ist, damit neue Befehle der Bibliothek nicht von selbst dazukommen. */
    private val FOREIGN_COMMANDS = Player.Commands.Builder().addAll(
        Player.COMMAND_PLAY_PAUSE,
        Player.COMMAND_PREPARE,
        Player.COMMAND_STOP,
        Player.COMMAND_SEEK_TO_DEFAULT_POSITION,
        Player.COMMAND_SEEK_IN_CURRENT_MEDIA_ITEM,
        Player.COMMAND_SEEK_TO_PREVIOUS_MEDIA_ITEM,
        Player.COMMAND_SEEK_TO_PREVIOUS,
        Player.COMMAND_SEEK_TO_NEXT_MEDIA_ITEM,
        Player.COMMAND_SEEK_TO_NEXT,
        Player.COMMAND_SEEK_BACK,
        Player.COMMAND_SEEK_FORWARD,
        Player.COMMAND_GET_CURRENT_MEDIA_ITEM,
        Player.COMMAND_GET_METADATA,
    ).build()
}
