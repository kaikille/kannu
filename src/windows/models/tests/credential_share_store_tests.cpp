#include <gtest/gtest.h>

#include <windows.h>
#include <wincred.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include "kannu/win/credential_share_store.h"

namespace kannu::win {
namespace {

constexpr const char* service = "app.kannu.credential-test";

// Writes to the Credential Manager of whoever runs it, under a service of its own, so it runs only
// with KANNU_CREDENTIAL_TESTS=1.
class CredentialShareStoreTest : public testing::Test {
protected:
    void SetUp() override {
        if (!std::getenv("KANNU_CREDENTIAL_TESTS"))
            GTEST_SKIP() << "Only KANNU_CREDENTIAL_TESTS=1 runs it";
        clear();
    }
    void TearDown() override {
        if (std::getenv("KANNU_CREDENTIAL_TESTS")) clear();
    }

    static void clear() {
        for (const std::string name : {service, "app.kannu.credential-test-other"})
            for (const auto* account : {"alice", "alicea", "bob"})
                CredentialShareStore(name).save(account, {});
    }
    static OwnLocationShare share(const std::string& groupId, char digit) {
        OwnLocationShare share;
        share.groupId = groupId;
        share.share = std::string(32, digit);
        share.current = {std::string(64, 'a'), std::string(64, 'b'), 5, 6};
        share.devices = {{std::string(64, '0'), 1}, {std::string(64, '1'), 2}};
        return share;
    }
    // Windows gives the entries in an order of its own.
    static std::vector<OwnLocationShare> load(const std::string& accountId,
                                              const std::string& name = service) {
        auto shares = CredentialShareStore(name).load(accountId);
        std::ranges::sort(shares, {}, &OwnLocationShare::share);
        return shares;
    }

    CredentialShareStore store{service};
};

TEST_F(CredentialShareStoreTest, keepsEachAccountsSharesApart) {
    EXPECT_TRUE(load("alice").empty());
    store.save("alice", {share("one", '1'), share("two", '2')});
    store.save("alicea", {share("four", '4')});
    store.save("bob", {share("three", '3')});
    EXPECT_EQ(load("alice"), (std::vector{share("one", '1'), share("two", '2')}));
    EXPECT_EQ(load("alicea"), std::vector{share("four", '4')});
    EXPECT_EQ(load("bob"), std::vector{share("three", '3')});
    EXPECT_TRUE(load("alice", "app.kannu.credential-test-other").empty());
    // The end of another service's name.
    EXPECT_TRUE(load("alice", "credential-test").empty());
}

TEST_F(CredentialShareStoreTest, savesOverWhatWasThere) {
    store.save("alice", {share("one", '1'), share("two", '2')});
    auto changed = share("two", '2');
    changed.current.secret = std::string(64, 'c');
    store.save("alice", {changed, share("three", '3')});
    EXPECT_EQ(load("alice"), (std::vector{changed, share("three", '3')}));
    store.save("alice", {});
    EXPECT_TRUE(load("alice").empty());
    store.save("alice", {});
}

// It would go along to a company's other PCs otherwise.
TEST_F(CredentialShareStoreTest, staysOnThisPc) {
    store.save("alice", {share("one", '1')});
    const std::wstring name =
        L"location-share.alice." + std::wstring(32, L'1') + L".app.kannu.credential-test";
    CREDENTIALW* entry = nullptr;
    ASSERT_TRUE(CredReadW(name.c_str(), CRED_TYPE_GENERIC, 0, &entry));
    EXPECT_EQ(entry->Persist, static_cast<DWORD>(CRED_PERSIST_LOCAL_MACHINE));
    CredFree(entry);
}

}  // namespace
}  // namespace kannu::win
