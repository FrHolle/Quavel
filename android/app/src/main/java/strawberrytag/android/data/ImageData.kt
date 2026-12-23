package strawberrytag.android.data

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import java.io.ByteArrayOutputStream
import java.io.InputStream

/** Begrenztes Einlesen und vorsichtiges Dekodieren von Bilddaten aus fremden Quellen (Dateien, Netz). */
object ImageData {
    /** Größte Coverdatei, die eingebettet wird. */
    const val MAX_BYTES = 10 * 1024 * 1024

    /** Größte Kantenlänge, die das Bild haben darf (schützt vor riesigen Pixelmaßen in kleinen Dateien). */
    private const val MAX_EDGE = 8192

    /** Ab der doppelten Kantenlänge wird ein Standbild für [stillJpeg] verkleinert. */
    private const val MAX_STILL_EDGE = 2048

    /** Liest höchstens [max] Bytes; ist der Strom länger, null. */
    fun readLimited(input: InputStream, max: Int = MAX_BYTES): ByteArray? {
        val out = ByteArrayOutputStream()
        val buf = ByteArray(64 * 1024)
        var total = 0
        while (true) {
            val n = input.read(buf)
            if (n < 0) return out.toByteArray()
            total += n
            if (total > max) return null
            out.write(buf, 0, n)
        }
    }

    /** Pixelmaße, wenn die Daten ein lesbares Bild mit vernünftiger Größe sind, sonst null. */
    fun bounds(data: ByteArray): Pair<Int, Int>? {
        val o = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeByteArray(data, 0, data.size, o)
        val w = o.outWidth
        val h = o.outHeight
        if (w <= 0 || h <= 0) return ExtraFormats.size(data)?.takeIf { maxOf(it.first, it.second) <= MAX_EDGE }
        return if (w <= MAX_EDGE && h <= MAX_EDGE) w to h else null
    }

    /** MIME-Typ des Bildes laut Inhalt (nicht laut Absender), oder null. */
    fun mimeType(data: ByteArray): String? {
        val o = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeByteArray(data, 0, data.size, o)
        return o.outMimeType?.takeIf { it == "image/jpeg" || it == "image/png" }
    }

    /** MIME-Typ, wenn das Bild als Cover eingebettet werden kann: JPEG, PNG oder ein animiertes Bild. */
    fun coverMimeType(data: ByteArray): String? {
        if (bounds(data) == null) return null
        return AnimatedImage.detect(data)?.mime ?: mimeType(data)
    }

    /** Erstes Bild als JPEG, für Dateien, die die Animation nicht aufnehmen können. */
    fun stillJpeg(data: ByteArray): ByteArray? {
        val bitmap = decode(data, MAX_STILL_EDGE) ?: return null
        val out = ByteArrayOutputStream()
        return if (bitmap.compress(Bitmap.CompressFormat.JPEG, 92, out)) out.toByteArray() else null
    }

    /** Dekodiert verkleinert auf etwa [maxPx] Kantenlänge. */
    fun decode(data: ByteArray, maxPx: Int): Bitmap? {
        val (w, h) = bounds(data) ?: return null
        var sample = 1
        while (maxOf(w, h) / (sample * 2) >= maxPx) sample *= 2
        val o = BitmapFactory.Options().apply { inSampleSize = sample }
        return runCatching { BitmapFactory.decodeByteArray(data, 0, data.size, o) }.getOrNull() ?: ExtraFormats.decode(data, maxPx)
    }
}
