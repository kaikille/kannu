#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <thread>
#include <utility>

#if !defined(_WIN32)
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "kannu/kannu_client.h"
#include "marmot_client.h"
#include "memory_secret_store.h"
#include "nsec.h"
#include "storage.h"
#include "storage_files.h"
#include "temporary_folder.h"

// Each test opens Marmot C's real runtime on a temporary root. It never starts it, or gives it a
// closed port of this machine as its only relay, so nothing leaves the device. The keys of the NIP-19 example: a public key, never a secret one.
namespace kannu {
namespace {

namespace fs = std::filesystem;

constexpr const char* exampleHex =
    "3bf0c63fcb93463407af97a5e5ee64fa883d107ef9e558472c4eb9aaaefa459d";
constexpr const char* exampleNpub =
    "npub180cvv07tjdrrgpa0j7j7tmnyl2yr6yr7l8j4s3evf6u64th6gkwsyjh6w6";

void expectError(Error::Code code, const std::function<void()>& body) {
    try {
        body();
        ADD_FAILURE() << "no error";
    } catch (const Error& error) {
        EXPECT_EQ(error.code(), code) << error.what();
    }
}

TEST(KannuClient, opensWithNoAccountsAndLeavesTheStoreEmpty) {
    test::TemporaryFolder folder;
    auto store = std::make_shared<test::MemorySecretStore>();
    KannuClient client(folder.configuration("alice"), store);
    EXPECT_TRUE(client.accounts().empty());
    EXPECT_EQ(store->count(), 0u);
    client.close();
    client.close();
}

TEST(KannuClient, aClientWithNoRelayIsNotConnected) {
    test::TemporaryFolder folder;
    KannuClient client(folder.configuration("alice"), std::make_shared<test::MemorySecretStore>());
    EXPECT_FALSE(client.isConnected());
}

TEST(KannuClient, resolvesKeysAndRefusesAnythingElse) {
    test::TemporaryFolder folder;
    KannuClient client(folder.configuration("alice"), std::make_shared<test::MemorySecretStore>());
    EXPECT_EQ(client.resolveMember(exampleHex), (Member{exampleHex, exampleNpub}));
    EXPECT_EQ(client.resolveMember(exampleNpub), (Member{exampleHex, exampleNpub}));
    EXPECT_EQ(client.resolveMember(std::string(" nostr:") + exampleNpub + "\n"),
              (Member{exampleHex, exampleNpub}));
    expectError(Error::Code::invalidMemberReference, [&] { client.resolveMember("not a key"); });
    expectError(Error::Code::invalidMemberReference, [&] { client.resolveMember("  "); });
}

TEST(KannuClient, aSecondClientOnTheSameRootIsRefused) {
    test::TemporaryFolder folder;
    const Configuration configuration = folder.configuration("alice");
    KannuClient first(configuration, std::make_shared<test::MemorySecretStore>());
    expectError(Error::Code::storageBusy, [&] {
        KannuClient second(configuration, std::make_shared<test::MemorySecretStore>());
    });
}

TEST(KannuClient, aRootReachedThroughALinkIsRefused) {
#if defined(_WIN32)
    GTEST_SKIP() << "Marmot C opens a root behind a link on Windows";
#endif
    test::TemporaryFolder folder;
    Configuration configuration = folder.configuration("real");
    std::filesystem::create_directory_symlink(configuration.rootPath, folder.path() / "link");
    configuration.rootPath = (folder.path() / "link").string();
    EXPECT_THROW(KannuClient(configuration, std::make_shared<test::MemorySecretStore>()), Error);
}

TEST(KannuClient, signingInTakesASecretKeyOnly) {
    test::TemporaryFolder folder;
    auto store = std::make_shared<test::MemorySecretStore>();
    KannuClient client(folder.configuration("alice"), store);
    expectError(Error::Code::invalidSecretKey, [&] { client.beginSignIn(exampleNpub); });
    expectError(Error::Code::invalidSecretKey, [&] { client.beginSignIn(exampleHex); });
    expectError(Error::Code::invalidSecretKey, [&] { client.beginSignIn("nsec1notakey"); });
    EXPECT_TRUE(client.accounts().empty());
    EXPECT_EQ(store->count(), 0u);
}

TEST(KannuClient, theNsecOfTheNip19ExampleKeyIsWhatTheSpecGives) {
    EXPECT_EQ(test::nsec("67dea2ed018072d675f5415ecfaed7d2597555e202d85b3d65ea4e58d2d92ffa"),
              "nsec1vl029mgpspedva04g90vltkh6fvh240zqtv9k0t9af8935ke9laqsnlfe5");
}

TEST(KannuClient, aCancelledSignInLeavesNoAccountAndNoKey) {
    test::TemporaryFolder folder;
    auto store = std::make_shared<test::MemorySecretStore>();
    KannuClient client(folder.configuration("alice"), store);
    const SignInProgress begun = client.beginSignIn(test::nsec(test::randomSecretKeyHex()));
    EXPECT_EQ(begun.accountId.size(), 64u);
    EXPECT_FALSE(begun.isReady);
    const auto pending = client.pendingSignIn(begun.accountId);
    ASSERT_TRUE(pending);
    EXPECT_EQ(pending->accountId, begun.accountId);
    client.cancelSignIn(begun.accountId);
    EXPECT_TRUE(client.accounts().empty());
    EXPECT_EQ(store->count(), 0u);
}

// An account whose relay is a closed port of this machine, so nothing of it leaves the device.
Configuration unreachable(const test::TemporaryFolder& folder) {
    Configuration configuration = folder.configuration("alice");
    configuration.relays = {"ws://127.0.0.1:9"};
    configuration.inboxRelays = configuration.relays;
    configuration.discoveryRelays = configuration.relays;
    configuration.allowsLoopbackRelays = true;
    return configuration;
}

std::vector<std::string> textsOf(const Account& account, const std::string& secretKeyHex) {
    return {account.id, account.npub, account.displayName, secretKeyHex, test::nsec(secretKeyHex)};
}

// Runs a step once after a key is written and before each removal of one, or refuses the removal.
struct WatchedSecretStore final : test::MemorySecretStore {
    std::atomic<bool> refuses = false;
    std::function<void(const std::string& accountIdHex)> onWrite;
    std::function<void()> onRemove;

    void writeSecret(const std::string& label, const std::string& accountIdHex,
                     const std::string& secretKeyHex) override {
        MemorySecretStore::writeSecret(label, accountIdHex, secretKeyHex);
        if (const auto once = std::exchange(onWrite, {})) once(accountIdHex);
    }
    void removeSecret(const std::string& label, const std::string& accountIdHex) override {
        if (onRemove) onRemove();
        if (refuses) throw std::runtime_error("the keyring is locked");
        MemorySecretStore::removeSecret(label, accountIdHex);
    }
};

// A keyring that is locked and fails every call, or that says it holds no key.
struct ShutSecretStore final : test::MemorySecretStore {
    enum class State { open, locked, empty };
    std::atomic<State> state = State::open;

    bool hasSecretForLabel(const std::string& label) override {
        return isRead() && MemorySecretStore::hasSecretForLabel(label);
    }
    bool hasSecretForAccountId(const std::string& accountIdHex) override {
        return isRead() && MemorySecretStore::hasSecretForAccountId(accountIdHex);
    }
    std::optional<std::string> loadSecret(const std::string& label,
                                          const std::string& accountIdHex) override {
        if (!isRead()) return std::nullopt;
        return MemorySecretStore::loadSecret(label, accountIdHex);
    }
    void writeSecret(const std::string& label, const std::string& accountIdHex,
                     const std::string& secretKeyHex) override {
        isRead();
        MemorySecretStore::writeSecret(label, accountIdHex, secretKeyHex);
    }

private:
    bool isRead() const {
        if (state == State::locked) throw std::runtime_error("the keyring is locked");
        return state == State::open;
    }
};

TEST(KannuClient, anotherKeyIsCheckedAgainstTheAccountsOwn) {
    test::TemporaryFolder folder;
    auto store = std::make_shared<test::MemorySecretStore>();
    KannuClient client(unreachable(folder), store);
    client.start();
    const Account account = client.createAccount();
    const auto check = [&](const std::string& key) { client.checkOtherKey(key, account); };
    for (const std::string& key : {std::string(), std::string(exampleNpub),
                                   std::string(exampleHex), std::string("nsec1notakey")})
        expectError(Error::Code::invalidSecretKey, [&] { check(key); });
    const std::string own = client.secretKey(account);
    expectError(Error::Code::accountAlreadyOnDevice, [&] { check(own); });
    expectError(Error::Code::accountAlreadyOnDevice, [&] { check(" " + own + "\n"); });
    EXPECT_NO_THROW(check(" " + test::nsec(test::randomSecretKeyHex()) + "\n"));
    EXPECT_EQ(client.accounts().size(), 1u);
    EXPECT_EQ(store->count(), 1u);
    client.close();
}

TEST(KannuClient, signingOutAndOpeningAgainLeavesNothingOfTheAccount) {
    test::TemporaryFolder folder;
    const Configuration configuration = unreachable(folder);
    auto store = std::make_shared<WatchedSecretStore>();
    std::vector<std::string> texts;
    {
        KannuClient client(configuration, store);
        client.start();
        const Account account = client.createAccount();
        const std::string key = store->secretKeyHex(account.id).value();
        texts = textsOf(account, key);
        EXPECT_EQ(client.secretKey(account), test::nsec(key));
        EXPECT_FALSE(client.unreadSignOut());

        // The mark is there before a room is left and before anything is deleted, and names
        // nobody. A room that is not left stops nothing.
        std::optional<SignOutResult> atTheRooms, during;
        store->onRemove = [&] { during = client.unreadSignOut(); };
        const SignOutResult result = client.signOut(account, [&] {
            atTheRooms = client.unreadSignOut();
            throw Error(Error::Code::other, "no relay");
        });
        EXPECT_EQ(atTheRooms, SignOutResult::interrupted());
        EXPECT_EQ(during, SignOutResult::interrupted());
        SignOutResult expected;
        expected.isKeyPackageLeft = true;
        EXPECT_EQ(result, expected);
        EXPECT_EQ(client.unreadSignOut(), expected);
        EXPECT_TRUE(client.accounts().empty());
        EXPECT_EQ(store->count(), 0u);
        client.close();
        // What makes erasing the storage necessary. Once this fails, Marmot C clears its cache.
        EXPECT_FALSE(test::filesNaming(folder.path(), texts).empty());
    }
    KannuClient client(configuration, store);
    EXPECT_EQ(test::filesNaming(folder.path(), texts), std::vector<std::string>());
    EXPECT_TRUE(client.accounts().empty());
    ASSERT_TRUE(client.unreadSignOut());
    EXPECT_TRUE(client.unreadSignOut()->isKeyPackageLeft);
    client.signOutWasRead();
    EXPECT_FALSE(client.unreadSignOut());

    store->onRemove = {};
    client.start();
    const Account next = client.createAccount();
    EXPECT_EQ(client.accounts(), std::vector<Account>{next});
}

TEST(KannuClient, aSignOutThatFailsWithTheAccountStillThereLeavesNoMark) {
    test::TemporaryFolder folder;
    KannuClient client(unreachable(folder), std::make_shared<test::MemorySecretStore>());
    client.start();
    Account account = client.createAccount();
    account.reference = "nobody";
    EXPECT_THROW(client.signOut(account), Error);
    EXPECT_FALSE(client.unreadSignOut());
    EXPECT_EQ(client.accounts().size(), 1u);
}

// Keeps an account's folder where it is until let go: Windows moves no folder with an open file in
// it, and elsewhere the folder around it lets nothing out.
class HeldAccount {
public:
    HeldAccount(const Configuration& configuration, const Account& account)
        : accounts_(storage::fromUtf8(configuration.rootPath) / "accounts") {
#if defined(_WIN32)
        file_.open(accounts_ / account.id / "held-by-the-test");
#else
        fs::permissions(accounts_, fs::perms::owner_read | fs::perms::owner_exec);
#endif
    }
    ~HeldAccount() { letGo(); }

    void letGo() {
#if defined(_WIN32)
        file_.close();
#else
        // By the end the storage may be erased, and this folder with it.
        std::error_code ignored;
        fs::permissions(accounts_, fs::perms::owner_all, ignored);
#endif
    }

private:
    fs::path accounts_;
    std::ofstream file_;
};

TEST(KannuClient, aSignOutTriesAgainWhileTheAccountsFolderCannotBeMoved) {
#if !defined(_WIN32)
    if (geteuid() == 0) GTEST_SKIP() << "nothing keeps root from moving a folder";
#endif
    test::TemporaryFolder folder;
    const Configuration configuration = unreachable(folder);
    auto store = std::make_shared<test::MemorySecretStore>();
    KannuClient client(configuration, store);
    client.start();
    const Account account = client.createAccount();
    const auto texts = textsOf(account, store->secretKeyHex(account.id).value());
    HeldAccount held(configuration, account);
    EXPECT_FALSE(client.signOut(account).isRemoved);
    EXPECT_FALSE(client.unreadSignOut().value().isRemoved);
    EXPECT_EQ(client.accounts().size(), 1u);
    EXPECT_EQ(store->count(), 1u);

    bool wasRefused = false;
    client.setLog([&](const std::string& line) {
        if (!line.starts_with("not everything was deleted")) return;
        wasRefused = true;
        held.letGo();
    });
    EXPECT_TRUE(client.signOut(account).isRemoved);
    EXPECT_TRUE(wasRefused);
    EXPECT_TRUE(client.unreadSignOut().value().isRemoved);
    EXPECT_TRUE(client.accounts().empty());
    EXPECT_EQ(store->count(), 0u);
    client.setLog({});
    client.close();
    // The next start erases the rest of the storage.
    KannuClient next(configuration, store);
    EXPECT_EQ(test::filesNaming(folder.path(), texts), std::vector<std::string>());
}

TEST(KannuClient, aCancelledSignInTriesAgainWhileTheAccountsFolderCannotBeMoved) {
#if !defined(_WIN32)
    if (geteuid() == 0) GTEST_SKIP() << "nothing keeps root from moving a folder";
#endif
    test::TemporaryFolder folder;
    const Configuration configuration = folder.configuration("alice");
    auto store = std::make_shared<test::MemorySecretStore>();
    KannuClient client(configuration, store);
    const SignInProgress begun = client.beginSignIn(test::nsec(test::randomSecretKeyHex()));
    Account account;
    account.id = begun.accountId;
    HeldAccount held(configuration, account);
    std::thread later([&] {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        held.letGo();
    });
    EXPECT_NO_THROW(client.cancelSignIn(begun.accountId));
    later.join();
    EXPECT_TRUE(client.accounts().empty());
    EXPECT_EQ(store->count(), 0u);
}

// The app must not take such an error for an account that is still there.
TEST(KannuClient, aSignOutThatFailsWithTheAccountGoneIsAnInterruptedOne) {
    test::TemporaryFolder folder;
    KannuClient client(unreachable(folder), std::make_shared<test::MemorySecretStore>());
    client.start();
    const Account account = client.createAccount();
    client.signOut(account);
    EXPECT_EQ(client.signOut(account), SignOutResult::interrupted());
    EXPECT_EQ(client.unreadSignOut(), SignOutResult::interrupted());
}

TEST(KannuClient, signingOutEndsTheSharesAndSaysWhenAGroupWasNotTold) {
    test::TemporaryFolder folder;
    const Configuration configuration = unreachable(folder);
    KannuClient client(configuration, std::make_shared<test::MemorySecretStore>());
    client.start();
    const auto signOut = [&](const std::function<bool()>& endShares) {
        const SignOutResult result = client.signOut(client.createAccount(), {}, endShares);
        EXPECT_EQ(client.unreadSignOut(), result);
        return result;
    };
    std::optional<SignOutResult> during;
    EXPECT_FALSE(signOut([&] {
                     during = client.unreadSignOut();
                     return true;
                 }).isSharingUntold);
    EXPECT_EQ(during, SignOutResult::interrupted());
    EXPECT_TRUE(signOut([] { return false; }).isSharingUntold);
    EXPECT_TRUE(signOut([]() -> bool { throw Error(Error::Code::other, "no relay"); })
                    .isSharingUntold);
    EXPECT_FALSE(signOut({}).isSharingUntold);
}

TEST(KannuClient, anInterruptedSignOutIsKeptUntilItIsRead) {
    test::TemporaryFolder folder;
    const Configuration configuration = unreachable(folder);
    auto store = std::make_shared<test::MemorySecretStore>();
    const storage::SignOutMark mark(configuration.rootPath);
    {
        KannuClient client(configuration, store);
        client.start();
        client.createAccount();
    }
    // Ended before Marmot had deleted anything: the account is still listed.
    mark.write(SignOutResult::interrupted());
    {
        KannuClient client(configuration, store);
        ASSERT_EQ(client.accounts().size(), 1u);
        EXPECT_EQ(client.unreadSignOut(), SignOutResult::interrupted());
        client.start();
        client.signOut(client.accounts().front());
    }
    // Ended after it: no account, and the storage goes now.
    mark.write(SignOutResult::interrupted());
    KannuClient client(configuration, store);
    SignOutResult expected = SignOutResult::interrupted();
    expected.isRemoved = true;
    EXPECT_EQ(client.unreadSignOut(), expected);
    // A new account has nothing to do with it.
    client.start();
    client.createAccount();
    EXPECT_FALSE(client.unreadSignOut());
}

#if !defined(_WIN32)
TEST(KannuClient, anAppThatEndsWhileItLeavesARoomFindsThatAtTheNextStart) {
    test::TemporaryFolder folder;
    const Configuration configuration = unreachable(folder);
    auto store = std::make_shared<test::MemorySecretStore>();
    const pid_t app = fork();
    ASSERT_GE(app, 0);
    if (app == 0) {
        KannuClient client(configuration, store);
        client.start();
        const Account account = client.createAccount();
        client.signOut(account, [] { _exit(7); });
        _exit(1);
    }
    int status = 0;
    ASSERT_EQ(waitpid(app, &status, 0), app);
    ASSERT_TRUE(WIFEXITED(status));
    ASSERT_EQ(WEXITSTATUS(status), 7);
    KannuClient client(configuration, store);
    EXPECT_EQ(client.accounts().size(), 1u);
    EXPECT_EQ(client.unreadSignOut(), SignOutResult::interrupted());
}
#endif

TEST(KannuClient, aStorageWithAKeyToDeleteStaysUntilTheKeyIsGone) {
    test::TemporaryFolder folder;
    const Configuration configuration = unreachable(folder);
    auto store = std::make_shared<WatchedSecretStore>();
    std::vector<std::string> texts;
    {
        KannuClient client(configuration, store);
        client.start();
        const Account account = client.createAccount();
        texts = textsOf(account, store->secretKeyHex(account.id).value());
        store->refuses = true;
        client.signOut(account);
        EXPECT_FALSE(client.unreadSignOut()->isRemoved);
    }
    const auto isRemovedAtTheNextStart = [&] {
        KannuClient client(configuration, store);
        EXPECT_TRUE(client.accounts().empty());
        return client.unreadSignOut().value().isRemoved;
    };
    EXPECT_FALSE(isRemovedAtTheNextStart());
    EXPECT_EQ(store->count(), 1u);
    store->refuses = false;
    EXPECT_TRUE(isRemovedAtTheNextStart());
    EXPECT_EQ(store->count(), 0u);
    EXPECT_EQ(test::filesNaming(folder.path(), texts), std::vector<std::string>());
}

// Marmot renames the list to its name once it is written, so one that ended before that lists no
// key.
TEST(KannuClient, aFileLeftBesideTheKeysToDeleteHoldsNothingInPlace) {
    test::TemporaryFolder folder;
    const Configuration configuration = unreachable(folder);
    auto store = std::make_shared<test::MemorySecretStore>();
    const fs::path listed = fs::path(configuration.rootPath) / ".pending-credential-cleanups";
    fs::create_directories(listed);
    std::ofstream(listed / ".0a1b.7.json.tmp.1") << "{";
    std::ofstream(fs::path(configuration.rootPath) / "witness") << "a name";
    KannuClient(configuration, store).close();
    EXPECT_FALSE(fs::exists(fs::path(configuration.rootPath) / "witness"));
}

TEST(KannuClient, aSignOutThatCannotBeMarkedDoesNotBegin) {
#if defined(_WIN32)
    GTEST_SKIP() << "a folder's mode keeps no file out there";
#endif
    test::TemporaryFolder folder;
    auto store = std::make_shared<test::MemorySecretStore>();
    KannuClient client(unreachable(folder), store);
    client.start();
    const Account account = client.createAccount();
    fs::permissions(folder.path(), fs::perms::owner_read | fs::perms::owner_exec);
    bool leavesRooms = false;
    expectError(Error::Code::other,
                [&] { client.signOut(account, [&] { leavesRooms = true; }); });
    EXPECT_FALSE(leavesRooms);
    fs::permissions(folder.path(), fs::perms::owner_all);
    EXPECT_EQ(client.accounts(), std::vector<Account>{account});
    EXPECT_EQ(store->count(), 1u);
    EXPECT_FALSE(client.unreadSignOut());
}

TEST(KannuClient, aStorageThatAnotherKannuHoldsIsBusy) {
    test::TemporaryFolder folder;
    const Configuration configuration = unreachable(folder);
    auto store = std::make_shared<test::MemorySecretStore>();
    const fs::path witness = fs::path(configuration.rootPath) / "witness";
    std::ofstream(witness) << "a name";
    {
        // Between Marmot's lock and the erase only Kannu's own keeps another out.
        const storage::Lock other(configuration.rootPath);
        ASSERT_FALSE(other.isBusy());
        expectError(Error::Code::storageBusy, [&] { KannuClient client(configuration, store); });
        EXPECT_TRUE(fs::exists(witness));
    }
    KannuClient client(configuration, store);
    EXPECT_FALSE(fs::exists(witness));
    EXPECT_TRUE(storage::Lock(configuration.rootPath).isBusy());
    client.close();
    EXPECT_FALSE(storage::Lock(configuration.rootPath).isBusy());
}

TEST(KannuClient, anAccountThatIsSignedOutIsRemovedAtTheStart) {
    test::TemporaryFolder folder;
    const Configuration configuration = unreachable(folder);
    auto store = std::make_shared<WatchedSecretStore>();
    std::vector<std::string> texts;
    {
        KannuClient client(configuration, store);
        client.start();
        const Account account = client.createAccount();
        texts = textsOf(account, store->secretKeyHex(account.id).value());
    }
    {
        test::MarmotCClient marmot(configuration, store);
        MarmotSignOutOutcome* outcome = nullptr;
        marmot.check(marmot_sign_out(marmot.get(), texts[0].c_str(), 0, &outcome));
        marmot_sign_out_outcome_free(outcome);
    }
    EXPECT_FALSE(test::filesNaming(folder.path(), texts).empty());
    // One that cannot be removed holds the storage in place, and the notice says so.
    storage::SignOutMark(configuration.rootPath).write(SignOutResult());
    store->refuses = true;
    {
        KannuClient client(configuration, store);
        EXPECT_TRUE(client.accounts().empty());
        EXPECT_FALSE(client.unreadSignOut().value().isRemoved);
    }
    store->refuses = false;
    KannuClient client(configuration, store);
    EXPECT_TRUE(client.unreadSignOut().value().isComplete());
    EXPECT_EQ(store->count(), 0u);
    EXPECT_EQ(test::filesNaming(folder.path(), texts), std::vector<std::string>());
}

TEST(KannuClient, aStorageWithAnAccountStaysAsItIs) {
    test::TemporaryFolder folder;
    const Configuration configuration = unreachable(folder);
    auto store = std::make_shared<test::MemorySecretStore>();
    const auto witness = std::filesystem::path(configuration.rootPath) / "witness";
    Account account;
    {
        KannuClient client(configuration, store);
        client.start();
        account = client.createAccount();
    }
    std::ofstream(witness) << "still here";
    KannuClient client(configuration, store);
    EXPECT_EQ(client.accounts(), std::vector<Account>{account});
    EXPECT_TRUE(std::filesystem::exists(witness));
}

// The storage of an account that was made and closed again, and what a start does with it.
struct Kept {
    Kept() {
        KannuClient client(configuration, store);
        client.start();
        account = client.createAccount();
        client.close();
        files = fileNames();
    }

    fs::path root() const { return configuration.rootPath; }
    fs::path accountFolder() const { return root() / "accounts" / account.id; }
    fs::path record() const { return accountFolder() / "account.json"; }

    // The databases and the record, by their paths. Marmot rewrites some of the rest.
    std::set<std::string> fileNames() const {
        std::set<std::string> names;
        for (const auto& entry : fs::recursive_directory_iterator(root())) {
            const auto name = entry.path().filename();
            if (name == "account.json" || name == "session.sqlite" ||
                name == "app-cache.sqlite3" || name == "shared.sqlite3")
                names.insert(fs::relative(entry.path(), root()).string());
        }
        return names;
    }
    void expectARefusedStartThatKeepsEverything() {
        expectError(Error::Code::other, [&] { KannuClient client(configuration, store); });
        EXPECT_EQ(fileNames(), files);
        EXPECT_EQ(store->count(), 1u);
    }
    void expectTheAccountBack() {
        KannuClient client(configuration, store);
        EXPECT_EQ(client.accounts(), std::vector<Account>{account});
    }

    test::TemporaryFolder folder;
    const Configuration configuration = unreachable(folder);
    std::shared_ptr<test::MemorySecretStore> store = std::make_shared<test::MemorySecretStore>();
    Account account;
    std::set<std::string> files;
};

TEST(KannuClient, anAccountWhoseRecordIsCutShortIsKept) {
    Kept kept;
    ASSERT_EQ(kept.files.size(), 4u);
    const fs::path whole = kept.folder.path() / "whole";
    fs::copy_file(kept.record(), whole);
    std::ofstream(kept.record(), std::ios::trunc) << "{\"label\":";
    kept.expectARefusedStartThatKeepsEverything();
    kept.expectARefusedStartThatKeepsEverything();
    fs::copy_file(whole, kept.record(), fs::copy_options::overwrite_existing);
    kept.expectTheAccountBack();
}

TEST(KannuClient, anAccountWhoseRecordIsGoneIsKept) {
    Kept kept;
    const fs::path aside = kept.folder.path() / "aside";
    fs::rename(kept.record(), aside);
    kept.files.erase(fs::relative(kept.record(), kept.root()).string());
    kept.expectARefusedStartThatKeepsEverything();
    fs::rename(aside, kept.record());
    kept.expectTheAccountBack();
}

TEST(KannuClient, anAccountThatMayNotBeReadIsKept) {
#if defined(_WIN32)
    GTEST_SKIP() << "a file's mode keeps nobody from reading it there";
#endif
    Kept kept;
    for (const fs::path& closed : {kept.record(), kept.accountFolder(), kept.root() / "accounts"}) {
        const auto open = fs::status(closed).permissions();
        fs::permissions(closed, fs::perms::none);
        expectError(Error::Code::other,
                    [&] { KannuClient client(kept.configuration, kept.store); });
        fs::permissions(closed, open);
        EXPECT_EQ(kept.fileNames(), kept.files) << closed;
        kept.expectTheAccountBack();
    }
}

// A finished sign-out and a cancelled sign-in, each before and after the lost record, and the
// mark of the sign-out.
TEST(KannuClient, anAccountThatCannotBeReadIsKeptBesideWhatOthersLeft) {
    test::TemporaryFolder folder;
    const Configuration configuration = unreachable(folder);
    auto store = std::make_shared<test::MemorySecretStore>();
    const fs::path accounts = fs::path(configuration.rootPath) / "accounts";
    Account account;
    {
        KannuClient client(configuration, store);
        client.start();
        client.signOut(client.createAccount());
        client.cancelSignIn(
            client.beginSignIn(test::nsec(test::randomSecretKeyHex())).accountId);
        // Neither leaves a folder, so a storage with nothing else is erased.
        EXPECT_EQ(storage::entries(accounts), std::vector<fs::path>());
        account = client.createAccount();
    }
    const fs::path record = accounts / account.id / "account.json";
    std::string whole;
    {
        std::ifstream stream(record, std::ios::binary);
        whole.assign(std::istreambuf_iterator<char>(stream), {});
    }
    SignOutResult unfinished;
    unfinished.isRemoved = false;
    storage::SignOutMark(configuration.rootPath).write(unfinished);
    std::ofstream(record, std::ios::trunc | std::ios::binary) << whole.substr(0, 10);
    expectError(Error::Code::other, [&] { KannuClient client(configuration, store); });
    EXPECT_FALSE(storage::SignOutMark(configuration.rootPath).read().value().isRemoved);
    std::ofstream(record, std::ios::trunc | std::ios::binary) << whole;
    KannuClient client(configuration, store);
    EXPECT_EQ(client.accounts(), std::vector<Account>{account});
}

TEST(Storage, onlyADirectoryIsAnAccount) {
    test::TemporaryFolder folder;
    fs::create_directories(folder.path() / "accounts" / "restored");
    std::ofstream(folder.path() / "accounts" / ".directory") << "[Desktop Entry]";
    const auto found = storage::accountFolders(folder.path());
    EXPECT_EQ(found.whole, std::set<std::string>{"restored"});
    EXPECT_TRUE(found.halfMade.empty());
}

TEST(KannuClient, anAccountThatCannotBeReadWhileTheAppRunsIsNoReasonForAnother) {
    Kept kept;
    KannuClient client(kept.configuration, kept.store);
    std::ofstream(kept.record(), std::ios::trunc) << "{";
    expectError(Error::Code::other, [&] { client.accounts(); });
    expectError(Error::Code::other, [&] { client.createAccount(); });
    expectError(Error::Code::other,
                [&] { client.beginSignIn(test::nsec(test::randomSecretKeyHex())); });
    EXPECT_EQ(kept.store->count(), 1u);
}

// Marmot writes the setup's record, then the key, which can wait for the keyring's password, and
// then the account's own record.
struct HalfMade {
    explicit HalfMade(bool isImported) {
        const fs::path before = folder.path() / "before";
        KannuClient client(configuration, store);
        client.start();
        store->onWrite = [&](const std::string& writtenId) {
            id = writtenId;
            fs::copy(root(), before, fs::copy_options::recursive);
        };
        if (isImported)
            client.beginSignIn(test::nsec(test::randomSecretKeyHex()));
        else
            client.createAccount();
        client.close();
        fs::remove_all(root());
        fs::copy(before, root(), fs::copy_options::recursive);
    }

    fs::path root() const { return configuration.rootPath; }
    fs::path accountFolder() const { return root() / "accounts" / id; }

    test::TemporaryFolder folder;
    const Configuration configuration = unreachable(folder);
    std::shared_ptr<WatchedSecretStore> store = std::make_shared<WatchedSecretStore>();
    std::string id;
};

// An app that makes a key where there is no account asks accounts() first.
TEST(KannuClient, anAccountWhoseKeyCannotBeReadIsNoReasonForAnother) {
    for (const auto state : {ShutSecretStore::State::locked, ShutSecretStore::State::empty}) {
        SCOPED_TRACE(state == ShutSecretStore::State::locked ? "locked" : "empty");
        test::TemporaryFolder folder;
        const Configuration configuration = unreachable(folder);
        auto store = std::make_shared<ShutSecretStore>();
        Account account;
        {
            KannuClient client(configuration, store);
            client.start();
            account = client.createAccount();
        }
        store->state = state;
        {
            KannuClient client(configuration, store);
            expectError(Error::Code::other, [&] { client.start(); });
            const auto listed = client.accounts();
            ASSERT_EQ(listed.size(), 1u);
            EXPECT_EQ(listed.front().id, account.id);
            expectError(Error::Code::other, [&] { client.createAccount(); });
            EXPECT_EQ(client.accounts().size(), 1u);
        }
        EXPECT_EQ(store->count(), 1u);
        store->state = ShutSecretStore::State::open;
        KannuClient client(configuration, store);
        client.start();
        EXPECT_EQ(client.accounts(), std::vector<Account>{account});
    }
}

TEST(KannuClient, aKeyThatTheKeyringRefusesLeavesNoAccount) {
    test::TemporaryFolder folder;
    const Configuration configuration = unreachable(folder);
    auto store = std::make_shared<ShutSecretStore>();
    store->state = ShutSecretStore::State::locked;
    for (int start = 0; start < 2; ++start) {
        KannuClient client(configuration, store);
        client.start();
        EXPECT_TRUE(client.accounts().empty());
        expectError(Error::Code::other, [&] { client.createAccount(); });
        EXPECT_TRUE(client.accounts().empty());
    }
    store->state = ShutSecretStore::State::open;
    KannuClient client(configuration, store);
    client.start();
    const Account account = client.createAccount();
    EXPECT_EQ(client.accounts(), std::vector<Account>{account});
    EXPECT_EQ(store->count(), 1u);
}

TEST(KannuClient, anAccountThatWasNeverWholeIsDeletedWithItsKey) {
    for (const bool isImported : {true, false}) {
        HalfMade half(isImported);
        ASSERT_EQ(storage::entries(half.accountFolder()),
                  std::vector<fs::path>{half.accountFolder() / ".account-setup.json"});
        ASSERT_EQ(half.store->count(), 1u);
        KannuClient client(half.configuration, half.store);
        EXPECT_EQ(half.store->count(), 0u);
        EXPECT_EQ(test::filesNaming(half.root(), {half.id}), std::vector<std::string>());
        EXPECT_TRUE(client.accounts().empty());
        client.start();
        EXPECT_NE(client.createAccount().id, half.id);
    }
}

TEST(KannuClient, aKeyOfAnAccountThatWasNeverWholeIsNotForgotten) {
    HalfMade half(true);
    half.store->refuses = true;
    {
        KannuClient client(half.configuration, half.store);
        EXPECT_TRUE(client.accounts().empty());
        EXPECT_EQ(half.store->count(), 1u);
        EXPECT_FALSE(test::filesNaming(half.root(), {half.id}).empty());
    }
    half.store->refuses = false;
    KannuClient(half.configuration, half.store).close();
    KannuClient client(half.configuration, half.store);
    EXPECT_EQ(half.store->count(), 0u);
    EXPECT_EQ(test::filesNaming(half.root(), {half.id}), std::vector<std::string>());
}

TEST(KannuClient, anythingBesideTheSetupsRecordMakesItAnAccount) {
    HalfMade half(true);
    const fs::path database = half.accountFolder() / "session.sqlite";
    std::ofstream(database) << "chats";
    expectError(Error::Code::other,
                [&] { KannuClient client(half.configuration, half.store); });
    EXPECT_EQ(fs::file_size(database), 5u);
    EXPECT_EQ(half.store->count(), 1u);
#if !defined(_WIN32)
    fs::remove(database);
    fs::permissions(half.accountFolder(), fs::perms::none);
    expectError(Error::Code::other,
                [&] { KannuClient client(half.configuration, half.store); });
    fs::permissions(half.accountFolder(), fs::perms::owner_all);
    EXPECT_EQ(half.store->count(), 1u);
    EXPECT_TRUE(fs::exists(half.accountFolder() / ".account-setup.json"));
#endif
}

TEST(Storage, whatCannotBeDeletedIsCountedAndTheRestGoes) {
#if defined(_WIN32)
    GTEST_SKIP() << "a folder's mode keeps no file there";
#endif
    test::TemporaryFolder folder;
    fs::create_directories(folder.path() / "locked");
    fs::create_directories(folder.path() / "open" / "deeper");
    fs::create_directory_symlink(folder.path() / "locked", folder.path() / "open" / "link");
    for (const char* file : {"locked/one", "open/deeper/two", "three"})
        std::ofstream(folder.path() / file) << "text";
    fs::permissions(folder.path() / "locked", fs::perms::owner_read | fs::perms::owner_exec);
    // The file in it and the folder itself.
    EXPECT_EQ(storage::erase(folder.path()), 2u);
    EXPECT_EQ(storage::entries(folder.path()), std::vector<fs::path>{folder.path() / "locked"});
    fs::permissions(folder.path() / "locked", fs::perms::owner_all);
    EXPECT_TRUE(fs::exists(folder.path() / "locked" / "one"));
    EXPECT_EQ(storage::erase(folder.path()), 0u);
    EXPECT_TRUE(fs::exists(folder.path()));
}

TEST(Storage, aMarkGivesBackWhatWasWrittenAndAnythingElseIsAnInterruptedOne) {
    test::TemporaryFolder folder;
    const std::string root = (folder.path() / "root").string();
    const storage::SignOutMark mark(root);
    EXPECT_FALSE(mark.read());
    const SignOutResult written{3, 2, true, true, false, false};
    EXPECT_TRUE(mark.write(written));
    EXPECT_EQ(mark.read(), written);
    EXPECT_TRUE(mark.write(SignOutResult()));
    EXPECT_EQ(mark.read(), SignOutResult());
    // One that an earlier Kannu wrote.
    SignOutResult earlier;
    earlier.groupsNotLeft = 1;
    std::ofstream(root + ".sign-out", std::ios::trunc)
        << "{\"groupsNotLeft\":1,\"groupsOfOtherDevice\":0,\"isKeyPackageLeft\":false,"
           "\"areDevicesNotReached\":false,\"isRemoved\":true,\"isInterrupted\":false}";
    EXPECT_EQ(mark.read(), earlier);
    for (const char* text : {"", "{", "[]", "{\"groupsNotLeft\":1}",
                             "{\"groupsNotLeft\":-1,\"groupsOfOtherDevice\":0,"
                             "\"isKeyPackageLeft\":false,\"areDevicesNotReached\":false,"
                             "\"isRemoved\":true,\"isInterrupted\":false}"}) {
        std::ofstream(root + ".sign-out", std::ios::trunc) << text;
        EXPECT_EQ(mark.read(), SignOutResult::interrupted()) << text;
    }
    mark.clear();
    EXPECT_FALSE(mark.read());
    EXPECT_EQ(storage::entries(folder.path()), std::vector<std::filesystem::path>());
}

TEST(KannuClient, aSubscriptionMayOutliveItsClient) {
    test::TemporaryFolder folder;
    std::unique_ptr<Subscription> events;
    {
        KannuClient client(folder.configuration("alice"),
                           std::make_shared<test::MemorySecretStore>());
        events = client.groupEvents([](const GroupEvent&) {});
    }
    events.reset();
}

}  // namespace
}  // namespace kannu
