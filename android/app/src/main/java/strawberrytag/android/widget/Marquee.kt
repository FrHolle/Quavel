package strawberrytag.android.widget

import android.content.Context
import android.graphics.Typeface
import android.text.TextPaint
import kotlin.math.ceil
import strawberrytag.android.R

/**
 * Laufband für einen Titel, der nicht ins Widget passt. Das übliche Marquee von Android läuft in Widgets nicht
 * verlässlich, deshalb verschiebt eine Animation aus dem Layout mehrere Kopien des Titels. Sie läuft im Launcher,
 * die App wird dafür nicht geweckt.
 */
class Marquee private constructor(val layout: Int, /** Breite einer Kopie samt Abstand in Pixeln. */ val width: Int) {

    /** Gleich, solange das Band für [title] unverändert weiterlaufen kann; nie negativ, -1 hieße „keine Kennung“. */
    fun stableId(title: String): Int = (title.hashCode() * 31 + width) and Int.MAX_VALUE

    /** Die Dauer steht fest im Layout. Damit das Tempo ähnlich bleibt, gibt es mehrere für Breiten bis [maxWidth] dp. */
    internal enum class Length(val maxWidth: Int, val layout: Int) {
        XS(240, R.layout.widget_marquee_1),
        S(400, R.layout.widget_marquee_2),
        M(640, R.layout.widget_marquee_3),
        L(1040, R.layout.widget_marquee_4),
        XL(1600, R.layout.widget_marquee_5),
    }

    companion object {
        /** Die Textfelder in `widget_marquee_copies.xml`. */
        val copies = listOf(
            R.id.widget_marquee_a, R.id.widget_marquee_b, R.id.widget_marquee_c,
            R.id.widget_marquee_d, R.id.widget_marquee_e, R.id.widget_marquee_f,
        )

        /** Abstand zwischen Ende und neuem Anfang des Titels in dp. */
        internal const val GAP = 40

        /** Die Angaben des Launchers zur Größe sind nicht auf das Pixel genau. */
        private const val TOLERANCE = 4

        /** Breite ohne Angabe des Launchers, wie minWidth in `res/xml/widget_*.xml`. */
        private const val DEFAULT_WIDTH = 250

        /** Laufband für [title] in einem Widget von [widgetWidth] dp, `null`, wenn der Titel hineinpasst. */
        fun of(context: Context, title: String, widgetWidth: Int): Marquee? {
            val res = context.resources
            val density = res.displayMetrics.density
            val paint = TextPaint().apply {
                typeface = Typeface.DEFAULT_BOLD
                textSize = res.getDimension(R.dimen.widget_title_size)
            }
            val text = paint.measureText(title) / density
            val length = lengthFor(text, room(context, widgetWidth)) ?: return null
            return Marquee(length.layout, ceil(copyWidth(text) * density).toInt())
        }

        /** Platz neben dem Cover in einem Widget von [widgetWidth] dp, auch in dp. */
        internal fun room(context: Context, widgetWidth: Int): Float {
            val res = context.resources
            val beside = 2 * res.getDimension(R.dimen.widget_padding) + res.getDimension(R.dimen.widget_cover_size) +
                res.getDimension(R.dimen.widget_cover_gap)
            return (if (widgetWidth > 0) widgetWidth else DEFAULT_WIDTH) - beside / res.displayMetrics.density
        }

        /** Passende Länge für einen Titel von [text] dp Breite, `null`, wenn er in [room] dp hineinpasst. */
        internal fun lengthFor(text: Float, room: Float): Length? {
            if (text <= room - TOLERANCE) return null
            return Length.entries.first { copyWidth(text) <= it.maxWidth }
        }

        /** Extrem lange Titel werden am Ende gekürzt. */
        internal fun copyWidth(text: Float) = minOf(text + GAP, Length.XL.maxWidth.toFloat())
    }
}
