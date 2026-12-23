package app.kannu.core.client

import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class StorageFilesTests {
    @get:Rule val folder = TemporaryFolder()

    private val id = "ab".repeat(32)
    private val files get() = StorageFiles(folder.root.path)

    private fun write(path: String, text: String = "") =
        File(folder.root, path).apply { parentFile?.mkdirs() }.writeText(text)

    private fun written(): List<String> = folder.root.walk().filter(File::isFile)
        .map { it.relativeTo(folder.root).path }.sorted().toList()

    @Test fun anAccountMarmotKitDoesNotListIsSeen() {
        assertFalse(files.holdsAccountBeside(emptyList()))
        write("shared.sqlite3")
        assertFalse(files.holdsAccountBeside(emptyList()))
        write("accounts/$id/account.json", "{\"label\":")
        assertTrue(files.holdsAccountBeside(emptyList()))
        assertTrue(files.holdsAccountBeside(listOf("another")))
        assertFalse(files.holdsAccountBeside(listOf(id)))
    }

    @Test fun anythingBesideTheSetupRecordCountsAsAnAccount() {
        File(folder.root, "accounts/$id").mkdirs()
        assertFalse(files.holdsAccountBeside(emptyList()))
        write("accounts/$id/.account-setup.json")
        assertFalse(files.holdsAccountBeside(emptyList()))
        write("accounts/$id/session.sqlite")
        assertTrue(files.holdsAccountBeside(emptyList()))
    }

    @Test fun aFileAmongTheAccountsIsNone() {
        write("accounts/$id", "no directory")
        assertFalse(files.holdsAccountBeside(emptyList()))
        assertFalse(files.hasKeyToDelete)
    }

    @Test fun accountsThatCannotBeListedStopTheStart() {
        write("accounts", "no directory")
        assertThrows(KannuError.AccountUnreadable::class.java) { files.holdsAccountBeside(emptyList()) }
        val missing = StorageFiles(File(folder.root, "missing").path)
        assertThrows(KannuError.AccountUnreadable::class.java) { missing.isEmpty }
    }

    @Test fun onlyAHalfMadeAccountIsRecordedAsSignedOut() {
        val other = "cd".repeat(32)
        write("accounts/$id/.account-setup.json")
        write("accounts/$other/.account-setup.json")
        write("accounts/$other/account.json", "{\"label\":")
        write("accounts/${"ef".repeat(32)}/.account-setup.json")
        write("accounts/${"ef".repeat(32)}/another-file")
        write("accounts/label/.account-setup.json")
        val before = written()
        files.recordHalfMadeAccounts()
        assertEquals((before + "accounts/$id/account.json").sorted(), written())
        assertEquals(
            """{"label":"$id","account_id_hex":"$id","local_signing":true,"signed_out":true}""",
            File(folder.root, "accounts/$id/account.json").readText())
        assertEquals("{\"label\":", File(folder.root, "accounts/$other/account.json").readText())
    }

    @Test fun erasingLeavesTheDirectoryEmpty() {
        assertTrue(files.isEmpty)
        write("shared.sqlite3")
        write("accounts/$id/.account-setup.json")
        assertFalse(files.isEmpty)
        assertTrue(files.erase())
        assertTrue(files.isEmpty)
    }

    @Test fun aKeyMarmotKitHasYetToDeleteIsSeen() {
        assertFalse(files.hasKeyToDelete)
        File(folder.root, ".pending-credential-cleanups").mkdirs()
        assertFalse(files.hasKeyToDelete)
        // As when the app was ended before MarmotKit had the entry in place.
        write(".pending-credential-cleanups/.$id.1.json.tmp.1", "{\"ver")
        write(".pending-credential-cleanups/.one.json")
        assertFalse(files.hasKeyToDelete)
        write(".pending-credential-cleanups/one.json")
        assertTrue(files.hasKeyToDelete)
    }

    @Test fun aHalfMadeAccountThatCouldNotBeRecordedStillHasItsKeyToDelete() {
        write("accounts/$id/.account-setup.json")
        // As when the app was ended while the record was written.
        write("accounts/$id/account.json.new", "{\"la")
        assertTrue(files.hasKeyToDelete)
        files.recordHalfMadeAccounts()
        assertEquals(
            listOf("accounts/$id/.account-setup.json", "accounts/$id/account.json"), written())
        assertFalse(files.hasKeyToDelete)
    }
}
