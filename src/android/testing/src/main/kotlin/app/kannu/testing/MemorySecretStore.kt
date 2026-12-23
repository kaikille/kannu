package app.kannu.testing

import dev.ipf.marmotkit.MarmotKitException
import dev.ipf.marmotkit.SecretStore
import java.util.concurrent.ConcurrentHashMap

/**
 * Keeps account keys in memory, so a test leaves none on the device. MarmotKit calls it from its
 * own threads.
 */
class MemorySecretStore : SecretStore {
    private data class Secret(val label: String, val key: String)

    private val secrets = ConcurrentHashMap<String, Secret>()

    override fun hasSecretForLabel(label: String) = secrets.values.any { it.label == label }

    override fun hasSecretForAccountId(accountIdHex: String) = secrets.containsKey(accountIdHex)

    override fun writeSecret(label: String, accountIdHex: String, secretKeyHex: String) {
        secrets[accountIdHex] = Secret(label, secretKeyHex)
    }

    override fun loadSecret(label: String, accountIdHex: String): String =
        secrets[accountIdHex]?.takeIf { it.label == label }?.key
            ?: throw MarmotKitException.SecretNotFound("no test key for this account")

    override fun removeSecret(label: String, accountIdHex: String) {
        secrets.remove(accountIdHex)
    }
}
