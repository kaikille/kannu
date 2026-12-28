package app.kannu.core.location

import java.io.File
import java.io.IOException
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class EncryptedShareStoreTests {
    @get:Rule val folder = TemporaryFolder()
    private val directory get() = File(folder.root, "shares")
    private var key: SecretKey? = null
    private var made = 0

    private fun store() = EncryptedShareStore(directory, find = { key }, make = {
        made += 1
        KeyGenerator.getInstance("AES").apply { init(256) }.generateKey().also { key = it }
    })

    private fun share(until: Long? = null) =
        OwnLocationShare(GROUP, "a1000000000000000000000000000001", until, OwnLocationShare.Keys.random(), at = 5)

    @Test fun keepsEachAccountsSharesOverARestart() {
        val alices = listOf(share(START), share())
        val bobs = listOf(share(START + 1))
        store().save(ALICE, alices)
        store().save(BOB, bobs)
        assertEquals(alices, store().load(ALICE))
        assertEquals(bobs, store().load(BOB))
        assertEquals("one key is enough", 1, made)
    }

    @Test fun nothingWasKeptOfAnAccountThatNeverShared() {
        assertEquals(emptyList<OwnLocationShare>(), store().load(ALICE))
        assertTrue(store().runningShares(START).isEmpty())
        store().save(ALICE, emptyList())
        assertFalse("nothing to keep makes no file", directory.exists())
        assertEquals("nor a key", 0, made)
    }

    @Test fun anEmptyListLeavesNothingOfTheAccount() {
        store().save(ALICE, listOf(share()))
        store().save(BOB, listOf(share()))
        store().save(ALICE, emptyList())
        assertEquals(listOf(BOB), directory.list()!!.toList())
    }

    @Test fun theFileShowsNothingOfAShareAndIsSealedAnewEachTime() {
        val shares = listOf(share())
        store().save(ALICE, shares)
        val first = File(directory, ALICE).readBytes()
        val text = String(first, Charsets.ISO_8859_1)
        for (secret in listOf(shares[0].current!!.secret, shares[0].current!!.key, shares[0].share, GROUP))
            assertFalse(secret in text)
        store().save(ALICE, shares)
        assertFalse(first.contentEquals(File(directory, ALICE).readBytes()))
    }

    @Test fun aFileWhoseKeyIsGoneCountsAsNothingKept() {
        store().save(ALICE, listOf(share()))
        key = null
        assertEquals(emptyList<OwnLocationShare>(), store().load(ALICE))
        assertFalse(File(directory, ALICE).exists())

        store().save(ALICE, listOf(share()))
        key = KeyGenerator.getInstance("AES").generateKey()
        assertEquals("sealed with an earlier key", emptyList<OwnLocationShare>(), store().load(ALICE))
        val again = listOf(share())
        store().save(ALICE, again)
        assertEquals(again, store().load(ALICE))
    }

    @Test fun aSaveThatFailsThrowsAndLeavesTheEarlierShares() {
        val shares = listOf(share())
        store().save(ALICE, shares)
        // Stands in the way of the new file.
        File(directory, "$ALICE.new").mkdir()
        assertThrows(IOException::class.java) { store().save(ALICE, listOf(share(), share())) }
        assertEquals(shares, store().load(ALICE))
    }

    @Test fun sharesThatCouldNotBeDeletedAreNoSuccess() {
        // Not empty, so it cannot be deleted.
        File(directory, "$ALICE/kept").mkdirs()
        assertThrows(IOException::class.java) { store().save(ALICE, emptyList()) }
    }

    @Test fun knowsWithoutAnAccountWhetherAShareRuns() {
        store().save(ALICE, listOf(share().copy(hasEnded = true), share(START)))
        assertTrue(store().runningShares(START - 1).isNotEmpty())
        assertTrue("its time has come", store().runningShares(START).isEmpty())
        store().save(BOB, listOf(share().copy(current = null, hasEnded = true, owesOff = true)))
        assertTrue(store().runningShares(START).isEmpty())
        store().save(BOB, listOf(share()))
        assertTrue("one without an end", store().runningShares(START).isNotEmpty())
    }

    private companion object {
        val ALICE = "a".repeat(64)
        val BOB = "b".repeat(64)
    }
}
