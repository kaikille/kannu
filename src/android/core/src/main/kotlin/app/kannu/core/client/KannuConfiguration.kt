package app.kannu.core.client

import android.content.Context
import android.system.Os
import java.io.File
import java.net.URI

data class KannuConfiguration(
    /** MarmotKit keeps every account's database under this directory and locks it for one process. */
    val rootPath: String,
    /** The relays a new account declares for itself, and the runtime's defaults. */
    val relays: List<String> = defaultRelays,
    /** Where an invitation to an account is sent. Declared separately as its inbox list. */
    val inboxRelays: List<String> = defaultRelays,
    /** Where signing in looks for an existing account's relay lists and profile. */
    val discoveryRelays: List<String> = defaultDiscoveryRelays,
    /**
     * Where the members' positions go, the same relays in every group: a member reads the positions of
     * another only where both ask. src/docs/map.md names them.
     */
    val positionRelays: List<String> = defaultPositionRelays,
    /**
     * The name account keys are stored under. Changing it strands the keys of an existing
     * install.
     */
    val keychainService: String = KEYCHAIN_SERVICE,
    /**
     * MarmotKit refuses a relay on the device itself, and any relay without TLS. This lets
     * `ws://127.0.0.1` and `ws://localhost` through, for a test relay reached through
     * `adb reverse`. A relay at any other address still needs `wss://` and a name, never a private
     * address.
     */
    val allowsLoopbackRelays: Boolean = false,
) {
    companion object {
        /**
         * Most public relays do not carry an invitation from one account to another. Add one here
         * only after the relay test passed on it alone; src/docs/design.md lists the ones tried.
         */
        val defaultRelays = listOf("wss://relay.primal.net")
        val defaultDiscoveryRelays =
            defaultRelays + listOf("wss://relay.damus.io", "wss://nos.lol", "wss://purplepag.es")
        val defaultPositionRelays = listOf("wss://relay.primal.net", "wss://nos.lol")
        const val KEYCHAIN_SERVICE = "app.kannu"

        /**
         * A debug build started with this extra, such as `ws://127.0.0.1:7777`, uses that relay
         * alone.
         */
        const val TEST_RELAY_EXTRA = "KannuTestRelay"

        /**
         * Asked by every device at each link of a call for the address its network shows to the
         * internet, so two devices behind different routers can try to reach each other. The
         * server's operator, Cloudflare, sees that address and nothing of the call. Empty means
         * calls connect only where the devices' own addresses reach each other, as at home.
         */
        val defaultStunServers = listOf("stun:stun.cloudflare.com:3478")

        /** Where [standard] puts the storage root. What the app itself keeps lies beside it. */
        fun root(context: Context, testRelay: String? = null): File =
            File(context.noBackupFilesDir, if (testRelay == null) "marmot" else "marmot-test")

        /**
         * Creates the storage root in the directory Android leaves out of every backup: the
         * databases are encrypted with keys that never leave the device, so a restored copy is
         * unreadable.
         *
         * With a test relay the app uses that relay alone, and a storage root and key names of
         * their own, so the accounts of the app's normal runs stay as they are.
         */
        fun standard(context: Context, testRelay: String? = null): KannuConfiguration {
            val root = root(context, testRelay)
            root.mkdirs()
            Os.chmod(root.path, 0b111_000_000)
            // MarmotKit refuses a root with a link anywhere in its path.
            val rootPath = root.canonicalPath
            if (testRelay == null) return KannuConfiguration(rootPath)
            return KannuConfiguration(
                rootPath = rootPath, relays = listOf(testRelay), inboxRelays = listOf(testRelay),
                discoveryRelays = listOf(testRelay), positionRelays = listOf(testRelay),
                keychainService = "$KEYCHAIN_SERVICE.test", allowsLoopbackRelays = isOnThisDevice(testRelay),
            )
        }

        fun isOnThisDevice(relay: String): Boolean =
            runCatching { URI(relay).host }.getOrNull() in setOf("127.0.0.1", "localhost")
    }
}
