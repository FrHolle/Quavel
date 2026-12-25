package strawberrytag.android.ui

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class CompactHeightTest {
    @Test fun phoneInLandscapeIsCompact() = assertTrue(isCompactHeight(1080, 2.625f))
    @Test fun phoneInPortraitIsNotCompact() = assertFalse(isCompactHeight(2340, 2.625f))
    @Test fun tabletInLandscapeIsNotCompact() = assertFalse(isCompactHeight(1600, 2f))
    @Test fun unknownSizeIsNotCompact() = assertFalse(isCompactHeight(0, 2.625f))
    @Test fun phoneInLandscapeIsWide() = assertTrue(isWideWindow(2340, 2.625f))
    @Test fun splitWindowInPortraitIsNotWide() = assertFalse(isWideWindow(1080, 2.625f))
}
