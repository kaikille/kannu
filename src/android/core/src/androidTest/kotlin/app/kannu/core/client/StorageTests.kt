package app.kannu.core.client

import app.kannu.core.TestDevice
import app.kannu.core.TestRoots
import app.kannu.core.filesHolding
import app.kannu.core.models.SignOutResult
import app.kannu.core.openMarmot
import app.kannu.testing.MemorySecretStore
import dev.ipf.marmotkit.Marmot
import dev.ipf.marmotkit.MarmotKitException
import dev.ipf.marmotkit.OnboardingOptionsFfi
import dev.ipf.marmotkit.SecretStore
import java.io.File
import kotlinx.coroutines.runBlocking
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** What a start finds and erases, on the real MarmotKit with no relay to answer it. */
class StorageTests {
    private val roots = TestRoots()
    private val configuration = roots.configuration("alice")

    @After fun removeStorage() = roots.remove()

    private suspend fun open(store: SecretStore = MemorySecretStore()) =
        KannuClient.open(configuration, store).also { it.start() }

    @Test fun theStartAfterASignOutErasesWhatMarmotKitLeaves() = runBlocking {
        val first = open()
        val account = first.createAccount()
        assertTrue(first.signOut(account).isRemoved)
        first.close()
        assertTrue("MarmotKit leaves nothing, so this test proves nothing", configuration.filesHolding(account.npub).isNotEmpty())

        val second = open()
        assertEquals(emptyList<File>(), configuration.filesHolding(account.id, account.npub, account.displayName))
        assertTrue(second.accounts().isEmpty())
        assertEquals(true, second.unreadSignOut()?.isRemoved)
        second.signOutWasRead()
        assertNull(second.unreadSignOut())
        assertNotNull(second.createAccount())
        second.close()
    }

    @Test fun aStorageWithAnAccountIsKeptWithItsMark() = runBlocking {
        val store = MemorySecretStore()
        val first = open(store)
        val account = first.createAccount()
        first.close()
        SignOutMark(configuration.rootPath).write(SignOutResult.interrupted)

        val second = open(store)
        assertEquals(listOf(account), second.accounts())
        assertEquals(SignOutResult.interrupted, second.unreadSignOut())
        second.close()
    }

    /** As the app would be ended between MarmotKit's cancelling and the account's removal. */
    @Test fun aSignInCutOffWhileItWasCancelledIsRemovedAtTheStart() = runBlocking {
        val store = MemorySecretStore()
        val accountId = beginAndEnd(store) { cancelOnboarding(it) }
        assertTrue(store.hasSecretForAccountId(accountId))

        val client = open(store)
        assertTrue(client.accounts().isEmpty())
        assertFalse(store.hasSecretForAccountId(accountId))
        assertEquals(emptyList<File>(), configuration.filesHolding(accountId))
        client.close()
    }

    @Test fun aSignInUnderWayGoesOnAfterAStart() = runBlocking {
        val store = MemorySecretStore()
        val accountId = beginAndEnd(store) {}

        val client = open(store)
        assertEquals(listOf(accountId), client.accounts().map { it.id })
        assertNotNull(client.pendingSignIn(accountId))
        client.close()
    }

    @Test fun aSignInCutOffBeforeItsAccountWasRecordedLosesItsKeyAtTheStart() = runBlocking {
        val store = MemorySecretStore()
        aHalfMadeAccountGoesWithItsKey(beginAndEnd(store) {}, store)
    }

    /** MarmotKit itself would go on with this one once it is started. */
    @Test fun aNewAccountCutOffBeforeItWasRecordedLosesItsKeyAtTheStart() = runBlocking {
        val store = MemorySecretStore()
        val first = open(store)
        val account = first.createAccount()
        first.close()
        aHalfMadeAccountGoesWithItsKey(account.id, store)
    }

    /** As the app would be ended between MarmotKit's storing the key and its record of the account. */
    private suspend fun aHalfMadeAccountGoesWithItsKey(accountId: String, store: MemorySecretStore) {
        val directory = File(configuration.rootPath, "accounts/$accountId")
        directory.listFiles().orEmpty().filter { it.name != ".account-setup.json" }.forEach(File::deleteRecursively)
        assertEquals(listOf(".account-setup.json"), directory.list().orEmpty().toList())
        assertTrue(store.hasSecretForAccountId(accountId))

        val client = open(store)
        assertTrue(client.accounts().isEmpty())
        assertFalse(store.hasSecretForAccountId(accountId))
        assertEquals(emptyList<File>(), configuration.filesHolding(accountId))
        client.close()
    }

    @Test fun anAccountWhoseRecordCannotBeReadIsKept() = runBlocking {
        val store = MemorySecretStore()
        val first = open(store)
        val account = first.createAccount()
        first.close()
        val directory = File(configuration.rootPath, "accounts/${account.reference}")
        val files = directory.list().orEmpty().sorted()
        assertTrue("$files", "session.sqlite" in files)
        val record = File(directory, "account.json")
        val whole = record.readText()
        record.writeText("{\"label\":")

        val error = runCatching { open(store) }.exceptionOrNull()
        assertEquals(KannuError.AccountUnreadable, error)
        assertEquals(files, directory.list().orEmpty().sorted())
        assertTrue(store.hasSecretForAccountId(account.id))

        record.writeText(whole)
        val second = open(store)
        assertEquals(listOf(account), second.accounts())
        second.close()
    }

    @Test fun anAccountThatBecomesUnreadableIsNotTakenForNone() = runBlocking {
        val client = open()
        val account = client.createAccount()
        val nsec = client.secretKey(account)
        File(configuration.rootPath, "accounts/${account.reference}/account.json").writeText("{\"label\":")

        for (call in listOf<suspend () -> Any>(client::accounts, client::createAccount, { client.beginSignIn(nsec) }))
            assertEquals(KannuError.AccountUnreadable, runCatching { call() }.exceptionOrNull())
        client.close()
    }

    @Test fun aSignOutLeavesItsMarkBeforeTheRoomsAndGoesOnWithoutThem() = runBlocking {
        val client = open()
        val account = client.createAccount()
        var mark: SignOutResult? = null
        val result = client.signOut(account, leaveRooms = {
            mark = client.unreadSignOut()
            throw KannuError.Other("a room was not left")
        })
        assertEquals(SignOutResult.interrupted, mark)
        assertTrue(result.isRemoved)
        assertEquals(result, client.unreadSignOut())
        client.close()
    }

    @Test fun aSignOutWhoseMarkCannotBeWrittenDoesNotBegin() = runBlocking {
        val store = MemorySecretStore()
        val client = open(store)
        val account = client.createAccount()
        // In the way of the mark, as a full disk would be.
        assertTrue(File("${configuration.rootPath}.sign-out.new").mkdirs())

        var wereRoomsLeft = false
        val error = runCatching { client.signOut(account, leaveRooms = { wereRoomsLeft = true }) }.exceptionOrNull()
        assertEquals(KannuError.StorageNotWritable, error)
        assertFalse(wereRoomsLeft)
        assertEquals(listOf(account), client.accounts())
        assertTrue(store.hasSecretForAccountId(account.id))
        assertNull(client.unreadSignOut())
        client.close()
    }

    private suspend fun beginAndEnd(store: SecretStore, thenDo: suspend Marmot.(String) -> Unit): String {
        val other = KannuClient.open(roots.configuration("other"), MemorySecretStore()).also { it.start() }
        val nsec = other.secretKey(other.createAccount())
        other.close()
        val marmot = openMarmot(configuration, store)
        marmot.start()
        val accountId = marmot.beginOnboarding(
            nsec,
            OnboardingOptionsFfi(
                defaultRelays = configuration.relays, discoveryRelays = configuration.relays,
                inboxRelays = configuration.relays, createMissingInboxList = false,
                passDeviceNoticeWhenNoneFound = false)).accountIdHex
        marmot.thenDo(accountId)
        marmot.shutdownAndClose()
        return accountId
    }

    private class StubbornStore(private val store: MemorySecretStore = MemorySecretStore()) : SecretStore by store {
        var isStubborn = true

        override fun removeSecret(label: String, accountIdHex: String) {
            if (isStubborn) throw MarmotKitException.Runtime("the key store does not answer")
            store.removeSecret(label, accountIdHex)
        }
    }

    @Test fun aKeyThatCouldNotBeDeletedKeepsTheStorageUntilItIs() = runBlocking {
        val store = StubbornStore()
        val first = open(store)
        val account = first.createAccount()
        assertFalse(first.signOut(account).isRemoved)
        first.close()

        val second = open(store)
        assertTrue(second.accounts().isEmpty())
        assertEquals(false, second.unreadSignOut()?.isRemoved)
        assertTrue(store.hasSecretForAccountId(account.id))
        second.close()

        store.isStubborn = false
        val third = open(store)
        assertEquals(true, third.unreadSignOut()?.isRemoved)
        assertFalse(store.hasSecretForAccountId(account.id))
        assertEquals(emptyList<File>(), configuration.filesHolding(account.id, account.npub))
        third.close()
    }
}
