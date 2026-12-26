@file:OptIn(ExperimentalCoroutinesApi::class)

package app.kannu.core.calls

import java.io.File
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.test.StandardTestDispatcher
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.runCurrent
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class CallChoicesTests {
    @get:Rule val folder = TemporaryFolder()
    private val file by lazy { File(folder.root, "marmot.call-choices") }

    private fun TestScope.kept() = KeptCallChoices(backgroundScope, file, StandardTestDispatcher(testScheduler))

    @Test fun whatThePersonChoseIsThereAtTheNextStart() = runTest {
        val choices = kept()
        assertEquals(CallChoices(), choices.value)
        choices.change { it.withVolume("bob", 0).withVolume("carol", 150).copy(hasChimes = false) }
        choices.change { it.withMuted(true).copy(isDeafened = true) }
        runCurrent()
        val again = kept().value
        assertEquals(choices.value, again)
        assertEquals(mapOf("bob" to 0, "carol" to 150), again.volumes)
        assertTrue(again.isMuted && again.isDeafened && !again.hasChimes)
    }

    @Test fun aChoiceTakenBackAtOnceIsNotWritten() = runTest {
        val choices = kept()
        choices.change { it.withMuted(true) }
        choices.change { it.withMuted(false) }
        runCurrent()
        assertFalse(file.exists())
    }

    @Test fun aForgottenChoiceIsNotKept() = runTest {
        val choices = kept()
        choices.change { it.withVolume("bob", 40).withMuted(true) }
        runCurrent()
        assertTrue(file.readText().contains("bob"))
        choices.forget()
        runCurrent()
        assertEquals(CallChoices(), choices.value)
        assertFalse(file.readText().contains("bob"))
        assertEquals(CallChoices(), kept().value)
    }

    @Test fun aFileThatIsNoneIsAsIfThereWereNone() = runTest {
        for (text in listOf("", "{", "[]", "{}", """{"volumes":{"bob":"loud"},"hasChimes":true,"isMuted":true,"isDeafened":false}""",
            """{"volumes":[],"hasChimes":true,"isMuted":true,"isDeafened":false}""")) {
            file.writeText(text)
            assertEquals(text, CallChoices(), kept().value)
        }
    }

    @Test fun aVolumeIsBetweenNothingAndTwiceAsLoud() {
        val choices = CallChoices()
        assertEquals(100, choices.volume("bob"))
        assertEquals(0, choices.withVolume("bob", -1).volume("bob"))
        assertEquals(200, choices.withVolume("bob", 201).volume("bob"))
        assertTrue(choices.withVolume("bob", 60).withVolume("bob", 100).volumes.isEmpty())
    }
}
