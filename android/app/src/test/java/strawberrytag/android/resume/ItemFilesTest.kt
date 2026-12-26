package strawberrytag.android.resume

import androidx.media3.common.MediaItem
import org.junit.Assert.assertEquals
import org.junit.Test

class ItemFilesTest {
    @Test fun namesReachTheDetectionOfWorks() {
        ItemFiles.remember("itemfiles-1", "Kapitel 1.m4b", "Hörbücher/Buch/")
        val input = ResumeTracker.defaultInput(MediaItem.Builder().setMediaId("itemfiles-1").build())
        assertEquals("Kapitel 1.m4b", input.fileName)
        assertEquals("Hörbücher/Buch", input.folder)
    }

    @Test fun unknownItemsHaveNoNames() {
        val input = ResumeTracker.defaultInput(MediaItem.Builder().setMediaId("itemfiles-2").build())
        assertEquals("", input.fileName)
        assertEquals("", input.folder)
    }
}
