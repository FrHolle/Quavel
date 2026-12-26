package strawberrytag.android.playback

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertThrows
import org.junit.Test

/** Die Weiterleitung ohne `Player.Listener`: Dessen Klassen brauchen Android. */
class CleanErrorsTest {
    /** `accept` muss überschrieben werden, `andThen` ist wie bei `Player.Listener` vorbelegt. */
    private fun wrap(target: java.util.function.Consumer<Any?>) =
        forwarding(java.util.function.Consumer::class.java, target) { if (it is Exception) "sauber" else it }

    @Test fun changesOnlyWhatItShould() {
        val seen = ArrayList<Any?>()
        @Suppress("UNCHECKED_CAST")
        val wrapped = wrap { seen += it } as java.util.function.Consumer<Any?>
        wrapped.accept("a")
        wrapped.accept(IllegalStateException("geheim"))
        wrapped.accept(null)
        assertEquals(listOf("a", "sauber", null), seen)
    }

    @Test fun passesDefaultMethodsOn() {
        val seen = ArrayList<Any?>()
        @Suppress("UNCHECKED_CAST")
        val wrapped = wrap { seen += it } as java.util.function.Consumer<Any?>
        wrapped.andThen { seen += "danach" }.accept("a")
        assertEquals(listOf<Any?>("a", "danach"), seen)
    }

    @Test fun canBeFoundAgain() {
        val target = java.util.function.Consumer<Any?> {}
        val wrapped = wrap(target)
        assertEquals(wrapped, wrapped)
        assertEquals(wrapped.hashCode(), wrapped.hashCode())
        assertNotEquals(wrapped, wrap(target))
    }

    @Test fun keepsExceptionsOfTheTarget() {
        @Suppress("UNCHECKED_CAST")
        val wrapped = wrap { throw IllegalStateException("x") } as java.util.function.Consumer<Any?>
        assertThrows(IllegalStateException::class.java) { wrapped.accept(1) }
    }
}
