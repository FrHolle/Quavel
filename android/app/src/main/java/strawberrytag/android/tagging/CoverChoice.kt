package strawberrytag.android.tagging

import strawberrytag.android.data.AnimatedImage
import strawberrytag.android.data.Song

private val m4aExtensions = setOf("m4a", "m4b", "m4p", "m4r", "mp4")

fun isM4a(fileExtension: String, mimeType: String): Boolean =
    fileExtension.lowercase() in m4aExtensions || mimeType == "audio/mp4" || mimeType == "audio/x-m4a"

val Song.isM4a: Boolean get() = isM4a(fileExtension, mimeType)

/**
 * Ein neu gewähltes Cover für eine oder mehrere Dateien. Es wird unverändert eingebettet; nur M4A kann manche
 * Animationen nicht aufnehmen. Dort kommt [m4aStill] (JPEG) hinein, oder das bisherige Cover bleibt.
 */
class CoverChoice(val data: ByteArray, val mime: String, val m4aStill: ByteArray? = null) {
    /** Ob die Animation in M4A-Dateien verloren ginge, dann wird vorher gefragt. */
    val lostInM4a: Boolean = AnimatedImage.lostInM4a(data)

    fun withStill(still: ByteArray) = CoverChoice(data, mime, still)

    fun changeFor(m4a: Boolean): CoverChange = when {
        !m4a || !lostInM4a -> CoverChange.Set(data, mime)
        m4aStill != null -> CoverChange.Set(m4aStill, "image/jpeg")
        else -> CoverChange.Keep
    }
}
