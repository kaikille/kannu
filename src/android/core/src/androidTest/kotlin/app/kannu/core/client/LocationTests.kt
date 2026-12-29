package app.kannu.core.client

import app.kannu.core.DistantRelay
import app.kannu.core.StageLog
import app.kannu.core.TestDevice
import app.kannu.core.TestRoots
import app.kannu.core.location.EncryptedShareStore
import app.kannu.core.location.LocationShares
import app.kannu.core.location.LocationShares.Outcome
import app.kannu.core.location.OwnLocationShare
import app.kannu.core.location.Position
import app.kannu.core.models.Account
import app.kannu.core.models.AccountSetupState
import app.kannu.core.openMarmot
import app.kannu.core.waitUntil
import app.kannu.testing.FakeLocationShareStore
import app.kannu.testing.FakePositionRelay
import app.kannu.testing.FakePositionTransport
import app.kannu.testing.MemorySecretStore
import java.io.File
import java.security.KeyStore
import java.util.UUID
import kotlin.coroutines.CoroutineContext
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.runBlocking
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeNotNull
import org.junit.Test

/** The live map on the phone's own key store and on a real MarmotKit. No position is real or reaches a relay. */
class LocationTests {
    private val roots = TestRoots()
    private val log = StageLog()
    private val alias = "app.kannu.instrumented.${UUID.randomUUID()}"
    private val directory = File(TestDevice.context.noBackupFilesDir, alias)

    @After fun clean() {
        roots.remove()
        directory.deleteRecursively()
        KeyStore.getInstance("AndroidKeyStore").apply { load(null) }.deleteEntry(alias)
    }

    @Test fun theSharesLieSealedWithAKeyOfThePhone() {
        val account = "a".repeat(64)
        val keys = OwnLocationShare.Keys.random()
        val share = OwnLocationShare("group", "b".repeat(32), current = keys, at = 1_700_000_000)
        assertEquals(emptyList<OwnLocationShare>(), EncryptedShareStore.inKeyStore(directory, alias).load(account))
        EncryptedShareStore.inKeyStore(directory, alias).save(account, listOf(share))

        assertEquals(listOf(share), EncryptedShareStore.inKeyStore(directory, alias).load(account))
        assertEquals(1, EncryptedShareStore.inKeyStore(directory, alias).runningShares(1_700_000_001).size)
        val kept = directory.walkTopDown().filter(File::isFile).toList()
        assertEquals(1, kept.size)
        val sealed = kept[0].readBytes().toString(Charsets.ISO_8859_1)
        for (text in listOf(keys.secret, keys.key, share.share)) assertFalse(text in sealed)
        val key = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }.getKey(alias, null)
        assertNull("the key can be read out", key.encoded)

        KeyStore.getInstance("AndroidKeyStore").apply { load(null) }.deleteEntry(alias)
        assertEquals(emptyList<OwnLocationShare>(), EncryptedShareStore.inKeyStore(directory, alias).load(account))
        assertEquals(emptyList<File>(), directory.listFiles().orEmpty().toList())
    }

    private class Person(
        val name: String, val configuration: KannuConfiguration, private val positions: FakePositionRelay,
        private val context: CoroutineContext, private val now: () -> Long,
    ) {
        val secrets = MemorySecretStore()
        lateinit var client: KannuClient
        lateinit var account: Account
        lateinit var shares: LocationShares

        suspend fun open() {
            client = KannuClient.open(configuration, secrets).also { it.start() }
            account = client.accounts().singleOrNull() ?: client.createAccount()
            waitUntil("$name is published") { client.setupState(account) == AccountSetupState.NetworkReady }
            shares = LocationShares.open(
                account, client, FakePositionTransport(listOf(positions)), FakeLocationShareStore(), context, now)
        }

        suspend fun close() {
            shares.close()
            client.close()
        }

        suspend fun latitudeOf(other: Person, groupId: String): Double? =
            shares.sharers(groupId).find { it.accountId == other.account.id }?.position?.latitude
    }

    @Test fun someoneTakenOutOfTheGroupReadsNoLaterPosition() = runBlocking {
        assumeNotNull(TestDevice.relay)
        val relay = DistantRelay(TestDevice.relay!!)
        val positions = FakePositionRelay()
        var ahead = 0L
        val now = { System.currentTimeMillis() + ahead }
        fun at(latitude: Double) = Position(latitude, 2.5, 5, now() / 1000)
        // One for all, since the fake relay is no safer than the devices over it.
        val context = Dispatchers.Default.limitedParallelism(1)
        val (alice, bob, carol) = listOf("alice", "bob", "carol").map { name ->
            Person(name, roots.configuration(name, relay.url), positions, context, now).also { it.open() }
        }
        val invitees = listOf(bob, carol).map { alice.client.resolveMember(it.account.npub) }
        val group = alice.client.createGroup("Kannu relay test", invitees, alice.account).groupId!!
        for (person in listOf(bob, carol)) {
            waitUntil("${person.name} is invited") { person.client.chats(person.account).first().any { it.id == group } }
            person.client.acceptInvitation(group, person.account)
        }
        waitUntil("Bob's device knows all three") { bob.client.roster(group, bob.account).devices.size == 3 }

        // MarmotKit lists a group from about 15 seconds after this device joined it.
        waitUntil("Bob shares") {
            try {
                bob.shares.start(group, position = at(1.5))
                true
            } catch (_: KannuError.NoRelayAnswered) {
                false
            }
        }
        carol.shares.openMap(group)
        waitUntil("Carol's map shows Bob") { carol.latitudeOf(bob, group) == 1.5 }
        log.stage("Bob shares and Carol's map shows it")

        // Kannu has no way to take a member out.
        alice.close()
        val marmot = openMarmot(alice.configuration, alice.secrets)
        marmot.start()
        marmot.removeMembers(alice.account.reference, group, listOf(carol.account.id))
        marmot.shutdownAndClose()
        ahead += 61_000
        waitUntil("Bob's next position goes out") {
            bob.shares.send(at(1.6))[group] == Outcome.Sent
        }
        // Not the last one, which can already be what takes the position under the old key away.
        assertNotEquals(positions.events[0].pubkey, positions.events[1].pubkey)
        alice.open()
        alice.shares.openMap(group)
        waitUntil("Alice's map shows Bob") { alice.latitudeOf(bob, group) == 1.6 }
        assertNotEquals(1.6, carol.latitudeOf(bob, group))
        log.stage("Carol was taken out, and Bob's next position had a key that only Alice got")

        assertEquals(LocationShares.Stopped.Told, bob.shares.stop(group))
        waitUntil("Bob is off Alice's map") { alice.shares.sharers(group).isEmpty() }
        assertTrue(bob.shares.own().isEmpty())
        listOf(alice, bob, carol).forEach { it.close() }
        relay.close()
    }
}
