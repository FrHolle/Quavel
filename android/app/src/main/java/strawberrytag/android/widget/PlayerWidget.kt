package strawberrytag.android.widget

import android.app.PendingIntent
import android.appwidget.AppWidgetManager
import android.appwidget.AppWidgetProvider
import android.content.BroadcastReceiver
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.os.Build
import android.os.Bundle
import android.provider.Settings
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
 * Player-Widget für den Startbildschirm, mit und ohne Analyzer ([WidgetAnalyzer]), jeweils in drei Varianten, die sich nur
 * im Hintergrund unterscheiden: deckend, halbtransparent und transparent. Der Inhalt kommt aus dem
 * PlaybackService; die Knöpfe gehen über [WidgetActionReceiver] an den laufenden Player.
 */
abstract class PlayerWidget(private val layout: Int) : AppWidgetProvider() {

    override fun onUpdate(context: Context, manager: AppWidgetManager, ids: IntArray) {
        ids.forEach { send(context, manager, it, layout, state) }
        WidgetAnalyzer.widgetsChanged(context)
    }

    override fun onDeleted(context: Context, ids: IntArray) = WidgetAnalyzer.widgetsChanged(context)

    /** Neue Größe: Der Titel kann jetzt hineinpassen oder nicht mehr. */
    override fun onAppWidgetOptionsChanged(context: Context, manager: AppWidgetManager, id: Int, options: Bundle) {
        send(context, manager, id, layout, state)
        WidgetAnalyzer.widgetsChanged(context)
    }

    companion object {
        /** Letzter Stand, damit neu hinzugefügte Widgets sofort das Richtige zeigen. */
        @Volatile
        private var state = WidgetState()

        /** Cover des laufenden Titels, die Farbe des Analyzers kommt daraus. */
        internal val cover: Bitmap? get() = state.cover

        private val withAnalyzer = listOf(
            OpaqueBoomWidget::class.java to R.layout.widget_boom_opaque,
            TranslucentBoomWidget::class.java to R.layout.widget_boom_translucent,
            TransparentBoomWidget::class.java to R.layout.widget_boom_transparent,
        )

        private val variants = withAnalyzer + listOf(
            OpaquePlayerWidget::class.java to R.layout.widget_player_opaque,
            TranslucentPlayerWidget::class.java to R.layout.widget_player_translucent,
            TransparentPlayerWidget::class.java to R.layout.widget_player_transparent,
        )

        fun update(context: Context, newState: WidgetState) {
            state = newState
            val manager = AppWidgetManager.getInstance(context)
            for ((cls, layout) in variants) {
                manager.getAppWidgetIds(ComponentName(context, cls)).forEach { send(context, manager, it, layout, newState) }
            }
        }

        /** Die platzierten Widgets mit Analyzer. */
        internal fun analyzers(context: Context): List<AnalyzerTarget> {
            val manager = AppWidgetManager.getInstance(context)
            return withAnalyzer.flatMap { (cls, layout) ->
                manager.getAppWidgetIds(ComponentName(context, cls)).map { id ->
                    // Hochkant gelten die kleinste Breite und die größte Höhe; quer streckt der Launcher das Bild.
                    val options = manager.getAppWidgetOptions(id)
                    val width = options.getInt(AppWidgetManager.OPTION_APPWIDGET_MIN_WIDTH)
                    val height = options.getInt(AppWidgetManager.OPTION_APPWIDGET_MAX_HEIGHT)
                    val (w, h) = AnalyzerImage.size(Marquee.room(context, width), analyzerHeight(context, height))
                    AnalyzerTarget(id, layout, w, h)
                }
            }
        }

        /** Was in einem Widget von [widgetHeight] dp neben Rand, Text und Knöpfen übrig bleibt. */
        private fun analyzerHeight(context: Context, widgetHeight: Int): Float {
            val res = context.resources
            val lines = 1.2f * (res.getDimension(R.dimen.widget_title_size) + res.getDimension(R.dimen.widget_artist_size))
            val others = 2 * res.getDimension(R.dimen.widget_boom_padding) + res.getDimension(R.dimen.widget_boom_button) + lines
            return (if (widgetHeight > 0) widgetHeight else DEFAULT_HEIGHT) - others / res.displayMetrics.density
        }

        /** Höhe ohne Angabe des Launchers, wie minHeight in `res/xml/widget_boom_*.xml`. */
        private const val DEFAULT_HEIGHT = 110

        private fun hasAnalyzer(layout: Int) = withAnalyzer.any { it.second == layout }

        private fun send(context: Context, manager: AppWidgetManager, id: Int, layout: Int, s: WidgetState) {
            val width = manager.getAppWidgetOptions(id).getInt(AppWidgetManager.OPTION_APPWIDGET_MIN_WIDTH)
            manager.updateAppWidget(id, views(context, layout, s).apply {
                // Auf Android 11 begänne das Band mit jedem Bild des Analyzers von vorn, dort steht der Titel.
                val canScroll = animationsOn(context) && (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S || !hasAnalyzer(layout))
                setTitle(context, s.title, width, canScroll)
            })
        }

        /** Ohne Animationen („Animationen entfernen“ in den Systemeinstellungen) steht der Titel und wird am Ende gekürzt. */
        private fun animationsOn(context: Context) =
            Settings.Global.getFloat(context.contentResolver, Settings.Global.ANIMATOR_DURATION_SCALE, 1f) != 0f

        /** Der Titel, als Laufband, wenn er in ein Widget von [widgetWidth] dp Breite nicht hineinpasst. */
        private fun RemoteViews.setTitle(context: Context, title: String, widgetWidth: Int, canScroll: Boolean) {
            val marquee = if (canScroll) Marquee.of(context, title, widgetWidth) else null
            setTextViewText(R.id.widget_title, title)
            setViewVisibility(R.id.widget_title, if (marquee == null) View.VISIBLE else View.GONE)
            setViewVisibility(R.id.widget_marquee_slot, if (marquee == null) View.GONE else View.VISIBLE)
            removeAllViews(R.id.widget_marquee_slot)
            if (marquee == null) return
            val band = RemoteViews(context.packageName, marquee.layout)
            band.setContentDescription(R.id.widget_marquee, title)
            for (copy in Marquee.copies) {
                band.setTextViewText(copy, title)
                band.setInt(copy, "setWidth", marquee.width)
            }
            // Jedes Update, auch ein teilweises, läuft im Launcher ganz durch. Nur mit gleicher Kennung behält er das laufende Band,
            // sonst begänne es etwa bei Pause von vorn. Android 11 kennt das noch nicht.
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) addStableView(R.id.widget_marquee_slot, band, marquee.stableId(title))
            else addView(R.id.widget_marquee_slot, band)
        }

        /** Alles außer dem Titel, siehe [setTitle]. */
        private fun views(context: Context, layout: Int, s: WidgetState) = RemoteViews(context.packageName, layout).apply {
            // Das Beispielbild gehört nur in die Vorschau.
            if (hasAnalyzer(layout)) setViewVisibility(R.id.widget_analyzer_sample, View.GONE)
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
        const val PLAY_PAUSE = "quavel.android.widget.PLAY_PAUSE"
        const val NEXT = "quavel.android.widget.NEXT"
        const val PREVIOUS = "quavel.android.widget.PREVIOUS"
    }
}

class OpaquePlayerWidget : PlayerWidget(R.layout.widget_player_opaque)
class TranslucentPlayerWidget : PlayerWidget(R.layout.widget_player_translucent)
class TransparentPlayerWidget : PlayerWidget(R.layout.widget_player_transparent)

class OpaqueBoomWidget : PlayerWidget(R.layout.widget_boom_opaque)
class TranslucentBoomWidget : PlayerWidget(R.layout.widget_boom_translucent)
class TransparentBoomWidget : PlayerWidget(R.layout.widget_boom_transparent)
