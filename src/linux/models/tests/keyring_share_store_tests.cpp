#include <gtest/gtest.h>

#include <QFile>
#include <QTemporaryDir>

#include <string>
#include <vector>

#include "kannu/models.h"
#include "kannu/models/keyring_share_store.h"

namespace kannu::models {
namespace {

// libsecret's own store in a file, which it uses in place of the desktop's keyring when told to. It
// opens one for the whole process, so each of these runs in a process of its own, as ctest does it.
class KeyringShareStoreTest : public testing::Test {
protected:
    KeyringShareStoreTest() {
        qputenv("SECRET_BACKEND", "file");
        qputenv("SECRET_FILE_TEST_PATH", path().toUtf8());
        qputenv("SECRET_FILE_TEST_PASSWORD", "a password for this test");
    }

    QString path() const { return folder_.filePath("keyring"); }

    static OwnLocationShare share(const std::string& groupId) {
        OwnLocationShare share;
        share.groupId = groupId;
        share.share = "00112233445566778899aabbccddeeff";
        share.current = {"a secret", "a key", 5, 6};
        share.devices = {{"alice", 1}};
        return share;
    }

    const QTemporaryDir folder_;
};

TEST_F(KeyringShareStoreTest, keepsEachAccountsSharesApart) {
    KeyringShareStore store("app.kannu.test");
    EXPECT_TRUE(store.load("alice").empty());
    store.save("alice", {share("one"), share("two")});
    store.save("bob", {share("three")});
    EXPECT_EQ(KeyringShareStore("app.kannu.test").load("alice"),
              (std::vector{share("one"), share("two")}));
    EXPECT_EQ(store.load("bob"), std::vector{share("three")});
    EXPECT_TRUE(KeyringShareStore("app.kannu.other").load("alice").empty());
}

TEST_F(KeyringShareStoreTest, savesOverWhatWasThere) {
    KeyringShareStore store("app.kannu.test");
    store.save("alice", {share("one")});
    store.save("alice", {share("two")});
    EXPECT_EQ(store.load("alice"), std::vector{share("two")});
    store.save("alice", {});
    EXPECT_TRUE(store.load("alice").empty());
    store.save("alice", {});
}

// Read as empty, a share that others see would be forgotten.
TEST_F(KeyringShareStoreTest, throwsWhenTheKeyringCannotBeRead) {
    QFile file(path());
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("no keyring");
    file.close();
    KeyringShareStore store("app.kannu.test");
    EXPECT_THROW(store.load("alice"), Error);
    EXPECT_THROW(store.save("alice", {share("two")}), Error);
}

}  // namespace
}  // namespace kannu::models
