package strawberrytag.android.widget

import android.animation.ValueAnimator
import android.app.KeyguardManager
import android.appwidget.AppWidgetManager
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.graphics.Bitmap
import android.os.PowerManager
import android.widget.RemoteViews
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Canvas
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.CanvasDrawScope
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.LayoutDirection
import androidx.core.content.ContextCompat
import androidx.media3.common.Player
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import strawberrytag.android.R
import strawberrytag.android.analyzer.AnalyzerFrame
import strawberrytag.android.analyzer.AnalyzerMotion
import strawberrytag.android.analyzer.AnalyzerStyle
import strawberrytag.android.analyzer.AnalyzerTap
import strawberrytag.android.ui.SonogramBitmap
import strawberrytag.android.ui.drawAnalyzerFilling
import strawberrytag.android.ui.theme.Strawberry
import strawberrytag.android.ui.theme.schemeFrom
import strawberrytag.android.ui.theme.seedFromCover

/** Ein Widget mit Analyzer auf dem Startbildschirm; [width] und [height] des Bildes in Pixeln. */
internal data class AnalyzerTarget(val id: Int, val layout: Int, val style: AnalyzerStyle, val width: Int, val height: Int)

/**
 * Analyzer in den Widgets. Widgets haben keine eigene Zeichenfläche, deshalb geht jedes Bild fertig gezeichnet an den
 * Launcher. Gerechnet wird nur, solange ein solches Widget platziert ist, Musik läuft und der Startbildschirm zu sehen
 * sein kann: Bildschirm an, nicht gesperrt, die eigene App nicht im Vordergrund. Ob eine andere App das Widget
 * verdeckt, sagt Android nicht. Alles auf dem Hauptthread aufrufen.
 */
class WidgetAnalyzer(private val context: Context, private val player: Player, private val scope: CoroutineScope) {
    private val manager = AppWidgetManager.getInstance(context)
    private val power = context.getSystemService(PowerManager::class.java)
    private val keyguard = context.getSystemService(KeyguardManager::class.java)
    private var targets = emptyList<AnalyzerTarget>()
    private var listening = false
    private var job: Job? = null

    private val screen = object : BroadcastReceiver() {
        // Beim Entsperren mit PIN meldet Android die Sperre hier noch als aktiv.
        override fun onReceive(context: Context, intent: Intent) = check(unlocked = intent.action == Intent.ACTION_USER_PRESENT)
    }

    private val playing = object : Player.Listener {
        override fun onIsPlayingChanged(isPlaying: Boolean) = check()
    }

    fun attach() {
        instance = this
        player.addListener(playing)
        val filter = IntentFilter(Intent.ACTION_SCREEN_ON).apply {
            addAction(Intent.ACTION_SCREEN_OFF)
            addAction(Intent.ACTION_USER_PRESENT)
        }
        // Exportiert, weil die Meldung zum Entsperren von der Systemoberfläche kommt, für Android eine andere App. Fälschen
        // kann sie trotzdem niemand, alle drei sind dem System vorbehalten.
        ContextCompat.registerReceiver(context, screen, filter, ContextCompat.RECEIVER_EXPORTED)
        targets = PlayerWidget.analyzers(context)
        check()
    }

    fun detach() {
        instance = null
        player.removeListener(playing)
        context.unregisterReceiver(screen)
        stop()
    }

    private fun canBeSeen(unlocked: Boolean = false) = targets.isNotEmpty() && !appVisible && power.isInteractive &&
        (unlocked || !keyguard.isKeyguardLocked) && ValueAnimator.areAnimatorsEnabled()

    private fun check(unlocked: Boolean = false) {
        if (!canBeSeen(unlocked)) return stop()
        // Bleibt bei Pause offen: Was schon in der Tonausgabe liegt, wird beim Weiterspielen gebraucht.
        if (!listening) AnalyzerTap.open()
        listening = true
        if (job?.isActive != true) job = scope.launch { run() }
    }

    private fun stop() {
        job?.cancel()
        job = null
        if (listening) AnalyzerTap.close()
        listening = false
    }

    /** Schickt Bilder, bis die Musik anhält und die Anzeige ausgeklungen ist. */
    private suspend fun run() {
        val motions = HashMap<AnalyzerStyle, AnalyzerMotion?>()
        val samples = FloatArray(AnalyzerMotion.SAMPLES)
        val painter = Painter()
        var last = System.nanoTime()
        var frames = 0
        // Vom letzten Mal kann noch ein Bild stehen, deshalb geht auch ein leeres erstes hinaus, danach keines mehr.
        val cleared = HashSet<Int>()
        while (true) {
            // Gesperrt werden kann auch, ohne dass der Bildschirm ausgeht.
            if (++frames % FRAMES_PER_SECOND == 0 && !canBeSeen()) return stop()
            val now = System.nanoTime()
            val seconds = (now - last) / 1e9f
            last = now
            val isPlaying = player.isPlaying
            val current = targets
            val cover = PlayerWidget.cover
            val quiet = withContext(Dispatchers.Default) {
                val rate = if (isPlaying) AnalyzerTap.audible(samples) else 0
                val frames = current.map { it.style }.distinct().associateWith { style ->
                    motions.getOrPut(style) { AnalyzerMotion.create(style) }?.next(samples.takeIf { rate > 0 }, rate, seconds)
                }
                for (target in current) {
                    ensureActive()
                    val frame = frames[target.style]
                    if (frame != null) cleared.remove(target.id) else if (!cleared.add(target.id)) continue
                    val image = painter.paint(target, frame, cover)
                    val views = RemoteViews(context.packageName, target.layout).apply { setImageViewBitmap(R.id.widget_analyzer, image) }
                    manager.partiallyUpdateAppWidget(target.id, views)
                }
                frames.values.all { it == null }
            }
            if (quiet && !isPlaying) return
            delay(FRAME_MS - (System.nanoTime() - now) / 1_000_000)
        }
    }

    /** Zeichnet in wiederverwendete Bilder; beim Senden werden sie kopiert. */
    private class Painter {
        private val bitmaps = HashMap<Pair<Int, Int>, Bitmap>()
        private val scope = CanvasDrawScope()
        private val sonogram = SonogramBitmap()
        private var cover: Bitmap? = null
        private var accent = accentOf(null)

        fun paint(target: AnalyzerTarget, frame: AnalyzerFrame?, cover: Bitmap?): Bitmap {
            if (cover !== this.cover) {
                this.cover = cover
                accent = accentOf(cover)
            }
            val bitmap = bitmaps.getOrPut(target.width to target.height) {
                Bitmap.createBitmap(target.width, target.height, Bitmap.Config.ARGB_8888)
            }
            bitmap.eraseColor(0)
            if (frame == null) return bitmap
            val size = Size(target.width.toFloat(), target.height.toFloat())
            scope.draw(Density(AnalyzerImage.PIXELS_PER_DP), LayoutDirection.Ltr, Canvas(bitmap.asImageBitmap()), size) {
                drawAnalyzerFilling(frame, accent, sonogram)
            }
            return bitmap
        }

        private fun accentOf(cover: Bitmap?): Color = schemeFrom(seedFromCover(cover) ?: Strawberry).primary
    }

    companion object {
        private const val FRAMES_PER_SECOND = 15
        private const val FRAME_MS = 1000L / FRAMES_PER_SECOND

        private var instance: WidgetAnalyzer? = null

        /** Solange die eigene App zu sehen ist, verdeckt sie den Startbildschirm. */
        var appVisible = false
            set(value) {
                field = value
                // Beim Verlassen der App kann eine andere Art gewählt sein.
                instance?.run {
                    if (!value) targets = PlayerWidget.analyzers(context)
                    check()
                }
            }

        /** Nach jeder Änderung an den platzierten Widgets. */
        internal fun widgetsChanged(context: Context) {
            val running = instance ?: return
            running.targets = PlayerWidget.analyzers(context)
            running.check()
        }
    }
}

/** Größe der Bilder für den Analyzer im Widget. */
internal object AnalyzerImage {
    /** Gröber als der Bildschirm: Jedes Bild geht an den Launcher, der es auf die Fläche streckt. */
    const val PIXELS_PER_DP = 2f
    private const val MAX_WIDTH = 720
    private const val MAX_HEIGHT = 400
    private const val MIN_SIDE = 24

    /** [width] und [height] der Fläche in dp. */
    fun size(width: Float, height: Float): Pair<Int, Int> =
        (width * PIXELS_PER_DP).toInt().coerceIn(MIN_SIDE, MAX_WIDTH) to (height * PIXELS_PER_DP).toInt().coerceIn(MIN_SIDE, MAX_HEIGHT)
}
