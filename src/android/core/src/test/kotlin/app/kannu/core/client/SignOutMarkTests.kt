package app.kannu.core.client

import app.kannu.core.models.SignOutResult
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class SignOutMarkTests {
    @get:Rule val folder = TemporaryFolder()

    private val storage get() = File(folder.root, "marmot").apply { mkdirs() }

    @Test fun theMarkOutlivesTheStorageUntilItIsRead() {
        val mark = SignOutMark(storage.path)
        assertNull(mark.read())
        mark.begin()
        assertEquals(SignOutResult.interrupted, mark.read())
        val result = SignOutResult(
            groupsNotLeft = 2, groupsOfOtherDevice = 1, isKeyPackageLeft = true, areDevicesNotReached = true,
            isRemoved = false, areGroupsUnsure = true, isSharingUntold = true)
        mark.write(result)
        assertEquals(emptyList<String>(), storage.list().orEmpty().toList())
        storage.deleteRecursively()
        assertEquals(result, SignOutMark(storage.path).read())
        mark.write(SignOutResult())
        assertEquals(SignOutResult(), mark.read())
        mark.clear()
        assertNull(mark.read())
        assertEquals(listOf("marmot"), folder.root.list().orEmpty().toList())
    }

    @Test fun aMarkFromBeforeTheLiveMapIsRead() {
        File("${storage.path}.sign-out").writeText(
            """{"groupsNotLeft":1,"groupsOfOtherDevice":0,"isKeyPackageLeft":false,""" +
                """"areDevicesNotReached":false,"isRemoved":true,"areGroupsUnsure":false}""")
        assertEquals(SignOutResult(groupsNotLeft = 1), SignOutMark(storage.path).read())
    }

    @Test fun aMarkCutOffInTheMiddleSaysTheSignOutWasInterrupted() {
        for (text in listOf("", "{\"groupsNotLeft\":1", "{}", "[]", "{\"groupsNotLeft\":\"many\"}")) {
            File("${storage.path}.sign-out").writeText(text)
            assertEquals(SignOutResult.interrupted, SignOutMark(storage.path).read())
        }
    }

    @Test fun aMarkThatCannotBeWrittenStopsASignOutOnlyBeforeItBegins() {
        val nowhere = SignOutMark(File(folder.root, "missing/marmot").path)
        assertThrows(KannuError.StorageNotWritable::class.java) { nowhere.begin() }
        nowhere.write(SignOutResult())
        assertNull(nowhere.read())
        nowhere.clear()
        assertTrue(folder.root.list().orEmpty().isEmpty())
    }
}
