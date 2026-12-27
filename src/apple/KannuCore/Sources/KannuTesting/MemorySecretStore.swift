import Foundation
import MarmotKit

/// Keeps account keys in memory, so no test and no `kannu-peer` touches the keychain. MarmotKit
/// calls it from its own threads, hence the lock.
package final class MemorySecretStore: SecretStore, @unchecked Sendable {
    private let lock = NSLock()
    private var secrets: [String: (label: String, key: String)] = [:]

    package init() {}

    package var count: Int { lock.withLock { secrets.count } }

    package func hasSecretForLabel(label: String) throws -> Bool {
        lock.withLock { secrets.values.contains { $0.label == label } }
    }

    package func hasSecretForAccountId(accountIdHex: String) throws -> Bool {
        lock.withLock { secrets[accountIdHex] != nil }
    }

    package func writeSecret(label: String, accountIdHex: String, secretKeyHex: String) throws {
        lock.withLock { secrets[accountIdHex] = (label, secretKeyHex) }
    }

    package func loadSecret(label: String, accountIdHex: String) throws -> String {
        try lock.withLock {
            guard let secret = secrets[accountIdHex], secret.label == label else {
                throw MarmotKitError.SecretNotFound(details: "no test key for this account")
            }
            return secret.key
        }
    }

    package func removeSecret(label: String, accountIdHex: String) throws {
        lock.withLock { secrets[accountIdHex] = nil }
    }
}
