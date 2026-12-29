import Foundation
import Security
import Testing

@testable import KannuCore

/// What the real store writes and how it names it. None of these opens the keychain.
@Suite struct LocationShareStoreTests {
    private var shares: [OwnLocationShare] {
        let keys = OwnLocationShare.Keys(secret: "1", key: "2", lastEventAt: 3, lastSentAt: 4)
        var running = OwnLocationShare(groupID: "group", share: "a", until: 5, current: keys)
        running.replaced = [OwnLocationShare.Keys(secret: "6", key: "7")]
        running.at = 8
        running.isAnnounced = true
        running.epoch = .max
        running.devices = ["alice": 1, "bob": 2]
        var ended = OwnLocationShare(groupID: "other", share: "b")
        ended.hasEnded = true
        ended.owesOff = true
        return [running, ended]
    }

    @Test func sharesComeBackAsTheyWereKept() throws {
        let kept = try JSONEncoder().encode(shares)
        #expect(try KeychainLocationShareStore.shares(in: kept) == shares)
    }

    @Test func whatCannotBeReadIsAnErrorThatQuotesNoneOfIt() throws {
        let kept = Data(#"[{"groupID":"group","share":"a","current":"secret"}]"#.utf8)
        let error = try #require(throws: KannuError.self) { try KeychainLocationShareStore.shares(in: kept) }
        #expect(error == .other("the kept location shares could not be read"))
    }

    @Test func anAccountsSharesAreOneItemBesideItsKey() {
        let item = KeychainLocationShareStore(keychainService: "app.kannu.test").item("alice")
        #expect(item[kSecClass] as? String == kSecClassGenericPassword as String)
        #expect(item[kSecAttrService] as? String == "app.kannu.test.location-shares")
        #expect(item[kSecAttrAccount] as? String == "alice")
        #expect(KeychainLocationShareStore().service == "app.kannu.location-shares")
    }

    /// The constant's name ends in ThisDeviceOnly: no backup and no other device gets the item.
    @Test func onlyThisDeviceReadsThem() {
        let access = KeychainLocationShareStore.access[kSecAttrAccessible] as? String
        #expect(access == kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly as String)
        #expect(KeychainLocationShareStore.access[kSecAttrSynchronizable] == nil)
    }
}
