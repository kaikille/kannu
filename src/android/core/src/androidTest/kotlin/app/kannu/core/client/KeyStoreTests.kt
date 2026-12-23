package app.kannu.core.client

import android.system.Os
import app.kannu.core.TestDevice
import app.kannu.core.TestRoots
import app.kannu.core.accountDirectories
import java.io.File
import java.security.KeyStore
import java.util.Base64
import java.util.UUID
import kotlinx.coroutines.runBlocking
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** The real MarmotKit with its own store for Android, with no relay to answer it. */
class KeyStoreTests {
    private val roots = TestRoots()
    private val service = "app.kannu.instrumented.${UUID.randomUUID()}"

    @After fun removeStorage() = roots.remove()

    @Test fun theKeyIsKeptAndLiesNowhereInTheClear() = runBlocking {
        val configuration = roots.configuration("alice").copy(keychainService = service)
        val first = KannuClient.open(configuration)
        first.start()
        val account = first.createAccount()
        val nsec = first.secretKey(account)
        first.close()

        val second = KannuClient.open(configuration)
        second.start()
        assertEquals(listOf(account.id), second.accounts().map { it.id })
        assertEquals(nsec, second.secretKey(account))

        val stored = preferences().filter { service in it.readText() }
        assertTrue("MarmotKit's store wrote nothing to the preferences", stored.isNotEmpty())
        assertEquals(emptyList<File>(), filesHolding(formsOf(nsec)))

        val keystore = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        val aliases = keystore.aliases().toList()
        assertTrue("no key in the Android Keystore", aliases.isNotEmpty())
        aliases.forEach { assertNull("$it can be read out", keystore.getKey(it, null)?.encoded) }

        assertTrue(second.signOut(account).isRemoved)
        second.close()
        assertEquals(emptyList<String>(), configuration.accountDirectories)

        val third = KannuClient.open(configuration)
        third.start()
        assertTrue(third.accounts().isEmpty())
        assertEquals(emptyList<File>(), filesHolding(formsOf(nsec) + account.id + account.npub + account.displayName))
        third.close()
    }

    /** As the app would be ended between MarmotKit's storing the key and its record of the account. */
    @Test fun theKeyOfASignInThatWasCutOffIsDeletedAtTheStart() = runBlocking {
        val other = KannuClient.open(roots.configuration("other").copy(keychainService = "$service.other"))
        other.start()
        val account = other.createAccount()
        val nsec = other.secretKey(account)
        assertTrue(other.signOut(account).isRemoved)
        other.close()

        val configuration = roots.configuration("alice").copy(keychainService = service)
        val first = KannuClient.open(configuration)
        first.start()
        assertEquals(account.id, first.beginSignIn(nsec).accountId)
        first.close()
        File(configuration.rootPath, "accounts/${account.id}").listFiles().orEmpty()
            .filter { it.name != ".account-setup.json" }.forEach(File::deleteRecursively)
        assertTrue(preferences().any { account.id in it.readText() })

        val second = KannuClient.open(configuration)
        assertTrue(second.accounts().isEmpty())
        assertEquals(emptyList<File>(), preferences().filter { account.id in it.readText() })
        second.close()
    }

    @Test fun theStorageRootIsOutsideBackupsAndClosedToOthers() {
        val context = TestDevice.context
        val normal = KannuConfiguration.standard(context)
        val test = KannuConfiguration.standard(context, "ws://127.0.0.1:7777")
        for (root in listOf(normal.rootPath, test.rootPath)) {
            assertEquals(context.noBackupFilesDir.canonicalFile, File(root).parentFile)
            assertEquals("700", Integer.toOctalString(Os.stat(root).st_mode and 0b111_111_111))
        }
        assertFalse(normal.allowsLoopbackRelays)
        assertTrue(test.allowsLoopbackRelays)
        assertFalse(normal.rootPath == test.rootPath)
        assertFalse(normal.keychainService == test.keychainService)
    }

    private fun filesHolding(texts: List<String>): List<File> =
        TestDevice.context.dataDir.walkTopDown().filter(File::isFile)
            .filter { file -> file.readBytes().toString(Charsets.ISO_8859_1).let { texts.any(it::contains) } }
            .toList()

    private fun preferences() =
        File(TestDevice.context.dataDir, "shared_prefs").listFiles().orEmpty().filter(File::isFile)

    /** The key as text, as its 32 bytes, and as those bytes in hex and in Base64. */
    private fun formsOf(nsec: String): List<String> {
        val key = bech32Data(nsec)
        assertEquals(32, key.size)
        val hex = key.joinToString("") { "%02x".format(it) }
        return listOf(
            nsec, key.toString(Charsets.ISO_8859_1), hex, hex.uppercase(),
            Base64.getEncoder().encodeToString(key).trimEnd('='),
            Base64.getEncoder().encodeToString(hex.toByteArray()).trimEnd('='))
    }

    private fun bech32Data(text: String): ByteArray {
        val digits = text.substringAfterLast('1').dropLast(6).map { "qpzry9x8gf2tvdw0s3jn54khce6mua7l".indexOf(it) }
        val bits = digits.flatMap { digit -> (4 downTo 0).map { digit shr it and 1 } }
        return bits.chunked(8).filter { it.size == 8 }
            .map { byte -> byte.fold(0) { value, bit -> value * 2 + bit }.toByte() }.toByteArray()
    }
}
