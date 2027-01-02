package strawberrytag.android.widget

import android.app.PendingIntent
import android.appwidget.AppWidgetManager
import android.appwidget.AppWidgetProvider
import android.content.BroadcastReceiver
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.os.Bundle
import android.provider.Settings
import android.util.TypedValue
import android.view.View
import android.widget.RemoteViews
import androidx.media3.common.Player
import strawberrytag.android.MainActivity
import strawberrytag.android.R
import strawberrytag.android.analyzer.AnalyzerStyle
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
    /** Ob vor und zurück etwas bewirken; bei einem einzelnen Sender nicht. */
    val skips: Boolean = true,
) {
    /** Für die Widgets mit kleinem Cover. */
    internal val thumbnail: Bitmap? by lazy {
        cover?.let {
            val side = maxOf(it.width, it.height)
            if (side <= SMALL_COVER) it
            else Bitmap.createScaledBitmap(it, maxOf(1, it.width * SMALL_COVER / side), maxOf(1, it.height * SMALL_COVER / side), true)
        }
    }

    internal companion object {
        const val SMALL_COVER = 192
        const val LARGE_COVER = 640
    }
}

/** Aufbau eines Widgets. */
internal enum class WidgetKind { Player, WithAnalyzer, FullScreen, AnalyzerOnly }

/** [second] ist dasselbe Layout unter einem anderen Namen, siehe [PlayerWidget.layoutNow]. */
private class Variant(val cls: Class<out PlayerWidget>, val layout: Int, val kind: WidgetKind, val second: Int = layout)

/**
 * Player-Widget für den Startbildschirm, mit und ohne Analyzer ([WidgetAnalyzer]) und nur mit Analyzer, jeweils in drei
 * Varianten, die sich nur im Hintergrund unterscheiden: deckend, halbtransparent und transparent. Dazu eines für einen
 * ganzen Bildschirm. Der Inhalt kommt aus dem
 * PlaybackService; die Knöpfe gehen über [WidgetActionReceiver] an den laufenden Player.
 */
abstract class PlayerWidget(layout: Int) : AppWidgetProvider() {
    private val variant by lazy { variants.first { it.layout == layout } }

    override fun onUpdate(context: Context, manager: AppWidgetManager, ids: IntArray) {
        ids.forEach { send(context, manager, it, variant, state) }
        WidgetAnalyzer.widgetsChanged(context)
        if (variant.kind == WidgetKind.FullScreen) PlaybackService.refreshWidget()
    }

    override fun onDeleted(context: Context, ids: IntArray) = WidgetAnalyzer.widgetsChanged(context)

    /** Neue Größe: Der Titel kann jetzt hineinpassen oder nicht mehr. */
    override fun onAppWidgetOptionsChanged(context: Context, manager: AppWidgetManager, id: Int, options: Bundle) {
        send(context, manager, id, variant, state)
        WidgetAnalyzer.widgetsChanged(context)
    }

    companion object {
        /** Letzter Stand, damit neu hinzugefügte Widgets sofort das Richtige zeigen. */
        @Volatile
        private var state = WidgetState()

        /** Cover des laufenden Titels, die Farbe des Analyzers kommt daraus. */
        internal val cover: Bitmap? get() = state.cover

        private val variants = listOf(
            Variant(OpaquePlayerWidget::class.java, R.layout.widget_player_opaque, WidgetKind.Player, R.layout.widget_player_opaque_2),
            Variant(TranslucentPlayerWidget::class.java, R.layout.widget_player_translucent, WidgetKind.Player, R.layout.widget_player_translucent_2),
            Variant(TransparentPlayerWidget::class.java, R.layout.widget_player_transparent, WidgetKind.Player, R.layout.widget_player_transparent_2),
            Variant(OpaqueBoomWidget::class.java, R.layout.widget_boom_opaque, WidgetKind.WithAnalyzer, R.layout.widget_boom_opaque_2),
            Variant(TranslucentBoomWidget::class.java, R.layout.widget_boom_translucent, WidgetKind.WithAnalyzer, R.layout.widget_boom_translucent_2),
            Variant(TransparentBoomWidget::class.java, R.layout.widget_boom_transparent, WidgetKind.WithAnalyzer, R.layout.widget_boom_transparent_2),
            Variant(FullScreenWidget::class.java, R.layout.widget_full, WidgetKind.FullScreen, R.layout.widget_full_2),
            Variant(OpaqueAnalyzerWidget::class.java, R.layout.widget_analyzer_opaque, WidgetKind.AnalyzerOnly),
            Variant(TranslucentAnalyzerWidget::class.java, R.layout.widget_analyzer_translucent, WidgetKind.AnalyzerOnly),
            Variant(TransparentAnalyzerWidget::class.java, R.layout.widget_analyzer_transparent, WidgetKind.AnalyzerOnly),
        )

        fun update(context: Context, newState: WidgetState) {
            if (newState.title != state.title) prefs(context).run { edit().putBoolean(SECOND, !getBoolean(SECOND, false)).apply() }
            state = newState
            val manager = AppWidgetManager.getInstance(context)
            for (variant in variants) ids(context, manager, variant).forEach { send(context, manager, it, variant, newState) }
        }

        /**
         * Jedes Update, auch ein teilweises, läuft im Launcher ganz durch. Was fest im Layout steht, bleibt dabei erhalten, auch das
         * laufende Band. Ein neuer Titel soll aber am Anfang beginnen; dafür wechselt das Widget zum gleichen Layout mit anderem Namen,
         * und der Launcher baut es neu auf. Der Stand ist gespeichert, weil das Widget das Ende der App überdauert.
         */
        private fun layoutNow(context: Context, variant: Variant) =
            if (prefs(context).getBoolean(SECOND, false)) variant.second else variant.layout

        private fun prefs(context: Context) = context.getSharedPreferences("widget", Context.MODE_PRIVATE)

        private const val SECOND = "secondLayout"

        private fun ids(context: Context, manager: AppWidgetManager, variant: Variant) =
            manager.getAppWidgetIds(ComponentName(context, variant.cls))

        /** Kantenlänge des Covers in Pixeln; ein großes wird nur geladen, wenn ein Widget es zeigt. */
        internal fun coverSize(context: Context): Int {
            val full = variants.first { it.kind == WidgetKind.FullScreen }
            return if (ids(context, AppWidgetManager.getInstance(context), full).isEmpty()) WidgetState.SMALL_COVER else WidgetState.LARGE_COVER
        }

        /** Die platzierten Widgets, für die Bilder gezeichnet werden. */
        internal fun analyzers(context: Context): List<AnalyzerTarget> {
            val manager = AppWidgetManager.getInstance(context)
            return variants.filter { it.kind != WidgetKind.Player }.flatMap { variant ->
                val style = if (variant.kind == WidgetKind.AnalyzerOnly) AnalyzerStyle.chosen(context) else AnalyzerStyle.Boom
                if (style == AnalyzerStyle.Off) emptyList() else ids(context, manager, variant).map { id ->
                    // Hochkant gelten die kleinste Breite und die größte Höhe; quer streckt der Launcher das Bild.
                    val options = manager.getAppWidgetOptions(id)
                    val width = options.getInt(AppWidgetManager.OPTION_APPWIDGET_MIN_WIDTH)
                    val height = options.getInt(AppWidgetManager.OPTION_APPWIDGET_MAX_HEIGHT)
                    val (w, h) = AnalyzerImage.size(analyzerWidth(context, variant.kind, width), analyzerHeight(context, variant.kind, height))
                    AnalyzerTarget(id, variant.layout, style, w, h)
                }
            }
        }

        private fun analyzerWidth(context: Context, kind: WidgetKind, widgetWidth: Int): Float {
            val all = (if (widgetWidth > 0) widgetWidth else Marquee.DEFAULT_WIDTH).toFloat()
            return when (kind) {
                WidgetKind.FullScreen -> all - 2 * context.dp(R.dimen.widget_full_padding)
                WidgetKind.AnalyzerOnly -> all - 2 * context.dp(R.dimen.widget_padding)
                else -> all - 2 * context.dp(R.dimen.widget_padding) - context.dp(R.dimen.widget_cover_size) - context.dp(R.dimen.widget_cover_gap)
            }
        }

        /** Was in einem Widget von [widgetHeight] dp neben Rand, Text und Knöpfen übrig bleibt. */
        private fun analyzerHeight(context: Context, kind: WidgetKind, widgetHeight: Int): Float {
            val all = (if (widgetHeight > 0) widgetHeight else DEFAULT_HEIGHT).toFloat()
            return when (kind) {
                WidgetKind.AnalyzerOnly -> all - 2 * context.dp(R.dimen.widget_padding)
                // Das Cover darüber bekommt dreimal so viel, siehe `widget_full.xml`.
                WidgetKind.FullScreen -> (all - 2 * context.dp(R.dimen.widget_full_padding) - context.dp(R.dimen.widget_full_button) -
                    LINE * (context.dp(R.dimen.widget_full_title_size) + context.dp(R.dimen.widget_full_artist_size))) / 4
                else -> all - 2 * context.dp(R.dimen.widget_boom_padding) - context.dp(R.dimen.widget_boom_button) -
                    LINE * (context.dp(R.dimen.widget_title_size) + context.dp(R.dimen.widget_artist_size))
            }
        }

        private fun Context.dp(dimen: Int) = resources.getDimension(dimen) / resources.displayMetrics.density

        /** Höhe einer Zeile, gemessen an der Schriftgröße. */
        private const val LINE = 1.2f

        /** Höhe ohne Angabe des Launchers, wie minHeight in `res/xml/widget_boom_*.xml`. */
        private const val DEFAULT_HEIGHT = 110

        private fun send(context: Context, manager: AppWidgetManager, id: Int, variant: Variant, s: WidgetState) {
            if (variant.kind == WidgetKind.AnalyzerOnly) return manager.updateAppWidget(id, analyzerViews(context, variant.layout, s))
            val width = manager.getAppWidgetOptions(id).getInt(AppWidgetManager.OPTION_APPWIDGET_MIN_WIDTH)
            val full = variant.kind == WidgetKind.FullScreen
            manager.updateAppWidget(id, views(context, variant, s).apply {
                val size = context.resources.getDimension(if (full) R.dimen.widget_full_title_size else R.dimen.widget_title_size)
                // Neben dem Cover oder über die ganze Breite: immer so breit wie der Analyzer.
                setTitle(s.title, if (animationsOn(context)) Marquee.of(context, s.title, analyzerWidth(context, variant.kind, width), size) else null, size)
            })
        }

        /** Ohne Animationen („Animationen entfernen“ in den Systemeinstellungen) steht der Titel und wird am Ende gekürzt. */
        private fun animationsOn(context: Context) =
            Settings.Global.getFloat(context.contentResolver, Settings.Global.ANIMATOR_DURATION_SCALE, 1f) != 0f

        /** Der Titel, als Laufband, wenn es [marquee] gibt. */
        private fun RemoteViews.setTitle(title: String, marquee: Marquee?, textSize: Float) {
            setTextViewText(R.id.widget_title, title)
            setViewVisibility(R.id.widget_title, if (marquee == null) View.VISIBLE else View.GONE)
            setViewVisibility(R.id.widget_marquee_slot, if (marquee == null) View.GONE else View.VISIBLE)
            if (marquee == null) return
            setViewVisibility(marquee.stub, View.VISIBLE)
            setContentDescription(R.id.widget_marquee, title)
            for (copy in Marquee.copies) {
                setTextViewText(copy, title)
                setTextViewTextSize(copy, TypedValue.COMPLEX_UNIT_PX, textSize)
                setInt(copy, "setWidth", marquee.width)
            }
        }

        /** Alles außer dem Titel, siehe [setTitle]. */
        private fun views(context: Context, variant: Variant, s: WidgetState) = RemoteViews(context.packageName, layoutNow(context, variant)).apply {
            // Das Beispielbild gehört nur in die Vorschau.
            if (variant.kind != WidgetKind.Player) setViewVisibility(R.id.widget_analyzer_sample, View.GONE)
            setTextViewText(R.id.widget_artist, if (s.active) s.artist else context.getString(R.string.nothing_playing))
            setViewVisibility(R.id.widget_source, if (s.source.isNotEmpty()) View.VISIBLE else View.GONE)
            setContentDescription(R.id.widget_source, context.getString(R.string.from_server_name, s.source))
            // Ein Cover füllt das Feld; das Noten-Symbol als Ersatz bekommt Rand.
            val full = variant.kind == WidgetKind.FullScreen
            val cover = if (full) s.cover else s.thumbnail
            val pad = if (cover != null) 0 else ((if (full) 72 else 14) * context.resources.displayMetrics.density).toInt()
            setViewPadding(R.id.widget_cover, pad, pad, pad, pad)
            if (cover != null) setImageViewBitmap(R.id.widget_cover, cover)
            else setImageViewResource(R.id.widget_cover, R.drawable.widget_note)
            setImageViewResource(R.id.widget_play, if (s.playing) R.drawable.widget_pause else R.drawable.widget_play)
            setContentDescription(R.id.widget_play, context.getString(if (s.playing) R.string.pause else R.string.play))

            listOf(R.id.widget_previous, R.id.widget_next).forEach { setViewVisibility(it, if (s.skips) View.VISIBLE else View.INVISIBLE) }

            val open = openApp(context)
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

        /** Nur der Analyzer; Text steht dort nur, wenn es nichts zu sehen gibt. */
        private fun analyzerViews(context: Context, layout: Int, s: WidgetState) = RemoteViews(context.packageName, layout).apply {
            val hint = when {
                AnalyzerStyle.chosen(context) == AnalyzerStyle.Off -> R.string.widget_analyzer_off
                !animationsOn(context) -> R.string.widget_analyzer_no_animations
                !s.active -> R.string.nothing_playing
                else -> null
            }
            setViewVisibility(R.id.widget_analyzer_sample, View.GONE)
            setViewVisibility(R.id.widget_analyzer, if (hint == null) View.VISIBLE else View.GONE)
            setViewVisibility(R.id.widget_hint, if (hint == null) View.GONE else View.VISIBLE)
            if (hint != null) setTextViewText(R.id.widget_hint, context.getString(hint))
            setOnClickPendingIntent(R.id.widget_root, openApp(context))
        }

        private fun openApp(context: Context): PendingIntent = PendingIntent.getActivity(
            context, 0,
            Intent(context, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
        )

        private fun action(context: Context, action: String): PendingIntent = PendingIntent.getBroadcast(
            context, action.hashCode(),
            Intent(action).setClass(context, WidgetActionReceiver::class.java),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
        )

        /** Zeichnet den letzten Stand neu, etwa in einer anderen Sprache oder mit einer anderen Art des Analyzers. */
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

class OpaqueAnalyzerWidget : PlayerWidget(R.layout.widget_analyzer_opaque)
class TranslucentAnalyzerWidget : PlayerWidget(R.layout.widget_analyzer_translucent)
class TransparentAnalyzerWidget : PlayerWidget(R.layout.widget_analyzer_transparent)

class FullScreenWidget : PlayerWidget(R.layout.widget_full)
