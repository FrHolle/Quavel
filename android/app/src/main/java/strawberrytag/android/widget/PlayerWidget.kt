package strawberrytag.android.widget

import android.app.PendingIntent
import android.appwidget.AppWidgetManager
import android.appwidget.AppWidgetProvider
import android.content.BroadcastReceiver
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.view.View
import android.widget.RemoteViews
import androidx.media3.common.Player
import strawberrytag.android.MainActivity
import strawberrytag.android.R
import strawberrytag.android.playback.PlaybackService

/** Was das Widget zeigt; `active` heißt, der Wiedergabedienst läuft und nimmt Knopfdrücke an. */
data class WidgetState(
    val title: String = "Quavel",
    val artist: String = "",
    val playing: Boolean = false,
    val cover: Bitmap? = null,
    val active: Boolean = false,
    /** Name des Servers (z. B. „Funkwhale“), wenn der Titel von dort kommt, sonst leer. */
    val source: String = "",
)

/**
 * Player-Widget für den Startbildschirm in drei Varianten, die sich nur im Hintergrund
 * unterscheiden: deckend, halbtransparent und transparent. Der Inhalt kommt aus dem
 * PlaybackService; die Knöpfe gehen über [WidgetActionReceiver] an den laufenden Player.
 */
abstract class PlayerWidget(private val layout: Int) : AppWidgetProvider() {

    override fun onUpdate(context: Context, manager: AppWidgetManager, ids: IntArray) {
        manager.updateAppWidget(ids, views(context, layout, state))
    }

    companion object {
        /** Letzter Stand, damit neu hinzugefügte Widgets sofort das Richtige zeigen. */
        @Volatile
        private var state = WidgetState()

        private val variants = listOf(
            OpaquePlayerWidget::class.java to R.layout.widget_player_opaque,
            TranslucentPlayerWidget::class.java to R.layout.widget_player_translucent,
            TransparentPlayerWidget::class.java to R.layout.widget_player_transparent,
        )

        fun update(context: Context, newState: WidgetState) {
            state = newState
            val manager = AppWidgetManager.getInstance(context)
            for ((cls, layout) in variants) {
                val ids = manager.getAppWidgetIds(ComponentName(context, cls))
                if (ids.isNotEmpty()) manager.updateAppWidget(ids, views(context, layout, newState))
            }
        }

        private fun views(context: Context, layout: Int, s: WidgetState) = RemoteViews(context.packageName, layout).apply {
            setTextViewText(R.id.widget_title, s.title)
            setTextViewText(R.id.widget_artist, if (s.active) s.artist else context.getString(R.string.nothing_playing))
            setViewVisibility(R.id.widget_source, if (s.source.isNotEmpty()) View.VISIBLE else View.GONE)
            setContentDescription(R.id.widget_source, context.getString(R.string.from_server_name, s.source))
            // Ein Cover füllt das Feld; das Noten-Symbol als Ersatz bekommt Rand.
            val pad = if (s.cover != null) 0 else (14 * context.resources.displayMetrics.density).toInt()
            setViewPadding(R.id.widget_cover, pad, pad, pad, pad)
            if (s.cover != null) setImageViewBitmap(R.id.widget_cover, s.cover)
            else setImageViewResource(R.id.widget_cover, R.drawable.widget_note)
            setImageViewResource(R.id.widget_play, if (s.playing) R.drawable.widget_pause else R.drawable.widget_play)
            setContentDescription(R.id.widget_play, context.getString(if (s.playing) R.string.pause else R.string.play))

            val open = PendingIntent.getActivity(
                context, 0,
                Intent(context, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
                PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
            )
            setOnClickPendingIntent(R.id.widget_root, open)
            if (s.active) {
                setOnClickPendingIntent(R.id.widget_previous, action(context, WidgetActionReceiver.PREVIOUS))
                setOnClickPendingIntent(R.id.widget_play, action(context, WidgetActionReceiver.PLAY_PAUSE))
                setOnClickPendingIntent(R.id.widget_next, action(context, WidgetActionReceiver.NEXT))
            } else {
                // Ohne laufende Wiedergabe gibt es nichts zu steuern: dann öffnet jeder Knopf die App.
                listOf(R.id.widget_previous, R.id.widget_play, R.id.widget_next).forEach { setOnClickPendingIntent(it, open) }
            }
        }

        private fun action(context: Context, action: String): PendingIntent = PendingIntent.getBroadcast(
            context, action.hashCode(),
            Intent(action).setClass(context, WidgetActionReceiver::class.java),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
        )

        /** Zeichnet den letzten Stand neu, etwa in einer anderen Sprache. */
        fun refresh(context: Context) = update(context, state)

        /** Ohne laufenden Dienst gibt es nichts zu steuern: Widget auf „Nichts wird gespielt“. */
        internal fun reset(context: Context) = update(context, WidgetState())
    }
}

/**
 * Nimmt die Knöpfe des Widgets an und reicht sie an den Player im laufenden PlaybackService.
 * Nicht exportiert; der Media3-Empfänger für Medientasten nimmt nur „Abspielen“ an,
 * deshalb dieser eigene Weg.
 */
class WidgetActionReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        if (intent.action == Intent.ACTION_LOCALE_CHANGED) {
            PlayerWidget.refresh(context)
            return
        }
        val player = PlaybackService.player
        if (player == null) {
            PlayerWidget.reset(context)
            return
        }
        when (intent.action) {
            PLAY_PAUSE -> if (player.playWhenReady && player.playbackState != Player.STATE_ENDED) {
                player.pause()
            } else {
                if (player.playbackState == Player.STATE_IDLE) player.prepare()
                if (player.playbackState == Player.STATE_ENDED) player.seekToDefaultPosition()
                player.play()
            }
            NEXT -> player.seekToNext()
            PREVIOUS -> player.seekToPrevious()
        }
    }

    companion object {
        const val PLAY_PAUSE = "strawberrytag.android.widget.PLAY_PAUSE"
        const val NEXT = "strawberrytag.android.widget.NEXT"
        const val PREVIOUS = "strawberrytag.android.widget.PREVIOUS"
    }
}

class OpaquePlayerWidget : PlayerWidget(R.layout.widget_player_opaque)
class TranslucentPlayerWidget : PlayerWidget(R.layout.widget_player_translucent)
class TransparentPlayerWidget : PlayerWidget(R.layout.widget_player_transparent)
