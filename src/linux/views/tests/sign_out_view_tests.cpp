#include <QClipboard>
#include <QGuiApplication>
#include <QLineEdit>
#include <QMimeData>
#include <QThreadPool>

#include <future>

#include "app_window.h"
#include "gate.h"

// From the profile to the end of a sign-out, by keyboard alone. ctest runs it once in each style.
namespace kannu {
namespace {

using test::eventually;
using Phase = KannuEnums::Phase;

// As long as a real one.
const char* const key = "nsec1alicessecretkeyalicessecretkeyalicessecretkeyalicessecretk";

class SignOutView : public test::AppWindow {
protected:
    SignOutView() {
        service->setAccounts({test::testAccount("alice")});
        service->setSecretKey(key);
        Chat invitation = chat("books", "Book<br>circle");
        invitation.isInvitation = true;
        service->setChats({chat("family", "Family"), chat("hiking", "Hiking<br>club"), invitation});
    }

    std::unique_ptr<models::SessionModel> makeSession() override {
        return std::make_unique<models::SessionModel>(
            [this] {
                if (onOpening) onOpening();
                return service;
            },
            std::chrono::milliseconds(5));
    }

    void openProfile() {
        ASSERT_TRUE(shows("Your key"));
        ASSERT_TRUE(reach("Your key"));
        press(Qt::Key_Space);
        ASSERT_TRUE(shows("Public key"));
    }
    void openQuestion() {
        openProfile();
        ASSERT_TRUE(reach("Sign out"));
        press(Qt::Key_Space);
        ASSERT_TRUE(shows("Sign out of this device?"));
        ASSERT_TRUE(eventually([&] { return focused() == "Cancel"; })) << focused().toStdString();
    }
    void openOtherKey() {
        openProfile();
        ASSERT_TRUE(reach("Use another key"));
        press(Qt::Key_Space);
        ASSERT_TRUE(shows("Kannu has one key at a time."));
        ASSERT_TRUE(eventually([&] { return isInKeyField(); }));
    }
    bool isInKeyField() const {
        const QQuickItem* item = window->activeFocusItem();
        return item && item->inherits("QQuickTextField") &&
               item->property("echoMode").toInt() == int(QLineEdit::Password);
    }
    void showKey() {
        ASSERT_TRUE(reach("Show secret key"));
        press(Qt::Key_Space);
        ASSERT_TRUE(shows(key));
        EXPECT_FALSE(says("Copied."));
        ASSERT_TRUE(reach("Copy"));
    }
    void copyKey() {
        showKey();
        press(Qt::Key_Space);
        EXPECT_TRUE(shows("Copied. Paste it somewhere safe before you close Kannu"));
    }

    bool hasNewKey() {
        return eventually(
            [&] { return session->phase() == Phase::Ready && session->accountId() == "created"; });
    }

    std::function<void()> onOpening;
};

TEST_F(SignOutView, theKeyboardLeadsFromTheProfileToTheNextKey) {
    OnlyAdminChats chats;
    chats.titles = {{ChatTitle::Kind::named, "Hiking<br>club", 3}};
    service->setOnlyAdminChats(chats);
    SignOutResult result;
    result.groupsNotLeft = 1;
    service->setSignOutResult(result);
    test::Gate leaving;
    leaving.shut();
    service->onSignOut([&] { leaving.pass(); });
    open();
    openQuestion();
    ASSERT_TRUE(shows("You are the only admin of these chats"));
    const auto names = items([](QQuickItem* item) {
        return item->property("text").toString().contains("<br>");
    });
    EXPECT_EQ(names.size(), 3u) << "a chat and an invitation in the list, a chat in the question";
    for (QQuickItem* name : names) EXPECT_EQ(name->property("lineCount").toInt(), 1);
    ASSERT_TRUE(reach("Sign out"));
    press(Qt::Key_Space);

    ASSERT_TRUE(eventually([&] { return leaving.holdsOne(); }));
    ASSERT_TRUE(shows("Signing out"));
    EXPECT_TRUE(says("Keep Kannu open until it is done."));
    EXPECT_FALSE(says("Family")) << "the chats stay in view";
    EXPECT_FALSE(says("Sign out of this device?"));
    // The next account's.
    service->setChats({});
    leaving.open();

    ASSERT_TRUE(shows("Signed out"));
    EXPECT_TRUE(says("1 chat still lists you as a member."));
    EXPECT_FALSE(says("A relay may still offer your key"));
    ASSERT_TRUE(eventually([&] { return focused() == "OK"; })) << focused().toStdString();
    press(Qt::Key_Space);
    EXPECT_TRUE(hasNewKey());
    EXPECT_FALSE(says("Signed out"));
    EXPECT_FALSE(says("Family"));
    openProfile();
}

TEST_F(SignOutView, closingTheWindowWaitsUntilTheStorageIsOpenAgain) {
    test::Gate leaving, opening;
    open();
    leaving.shut();
    opening.shut();
    service->onSignOut([&] { leaving.pass(); });
    onOpening = [&] { opening.pass(); };
    session->signOut();
    ASSERT_TRUE(eventually([&] { return leaving.holdsOne(); }));
    ASSERT_TRUE(shows("Keep Kannu open until it is done."));

    window->close();
    EXPECT_TRUE(shows("Kannu closes by itself once it is done."));
    EXPECT_FALSE(says("Keep Kannu open"));
    EXPECT_FALSE(says("Close anyway"));
    leaving.open();
    ASSERT_TRUE(eventually([&] { return opening.holdsOne(); }));
    window->close();
    EXPECT_TRUE(window->isVisible()) << "the storage is not erased yet";
    EXPECT_TRUE(says("Kannu closes by itself once it is done."));
    opening.open();
    EXPECT_TRUE(eventually([&] { return !window->isVisible(); }));
    EXPECT_EQ(session->phase(), Phase::Welcome);
    EXPECT_EQ(service->creations(), 0);
}

TEST_F(SignOutView, theWindowStaysWhileTheClipboardWouldLoseTheKey) {
    for (const bool isCopiedOver : {false, true}) {
        SCOPED_TRACE(isCopiedOver);
        service->setAccounts({test::testAccount("alice")});
        open();
        openQuestion();
        copyKey();

        test::Gate leaving;
        leaving.shut();
        service->onSignOut([&] { leaving.pass(); });
        ASSERT_TRUE(reach("Sign out"));
        press(Qt::Key_Space);
        ASSERT_TRUE(eventually([&] { return leaving.holdsOne(); }));
        ASSERT_TRUE(shows("Keep Kannu open until it is done."));
        EXPECT_FALSE(says("Paste it somewhere safe first"));
        window->setProperty("closeAnywayAfter", 200);
        ASSERT_TRUE(shows("Close anyway"));
        EXPECT_TRUE(says("Paste it somewhere safe first"));
        window->close();
        EXPECT_TRUE(shows("Keep Kannu open until it is done."));
        EXPECT_TRUE(says("Paste it somewhere safe first"));
        EXPECT_FALSE(says("Kannu closes by itself"));
        if (isCopiedOver) {
            QGuiApplication::clipboard()->setText("something else");
            EXPECT_TRUE(shows("Kannu closes by itself once it is done."));
            EXPECT_FALSE(says("Paste it somewhere safe first"));
        }
        leaving.open();
        if (isCopiedOver) {
            EXPECT_TRUE(eventually([&] { return !window->isVisible(); }));
            continue;
        }
        ASSERT_TRUE(shows("Signed out"));
        EXPECT_TRUE(says("The secret key you copied may be gone once Kannu closes."));
        QCoreApplication::processEvents();
        EXPECT_TRUE(window->isVisible());
        ASSERT_TRUE(eventually([&] { return focused() == "OK"; })) << focused().toStdString();
        press(Qt::Key_Space);
        EXPECT_TRUE(eventually([&] { return !says("Signed out"); }));
        EXPECT_TRUE(window->isVisible());
        EXPECT_EQ(session->phase(), Phase::Welcome);
        EXPECT_EQ(service->creations(), 0);
    }
}

TEST_F(SignOutView, aKeyCopiedEarlierIsNotTakenForTheNextAccounts) {
    open();
    openQuestion();
    copyKey();
    ASSERT_TRUE(reach("Sign out"));
    press(Qt::Key_Space);
    ASSERT_TRUE(shows("Signed out"));
    ASSERT_TRUE(eventually([&] { return focused() == "OK"; })) << focused().toStdString();
    press(Qt::Key_Space);
    ASSERT_TRUE(hasNewKey());

    test::Gate leaving;
    leaving.shut();
    service->onSignOut([&] { leaving.pass(); });
    openQuestion();
    EXPECT_FALSE(says("Copied."));
    ASSERT_TRUE(reach("Sign out"));
    press(Qt::Key_Space);
    ASSERT_TRUE(eventually([&] { return leaving.holdsOne(); }));
    window->close();
    EXPECT_TRUE(shows("of an account you signed out of earlier. It may be gone once Kannu closes."));
    EXPECT_FALSE(says("Kannu closes by itself"));
    leaving.open();
    ASSERT_TRUE(shows("Signed out"));
    EXPECT_TRUE(says("of an account you signed out of earlier."));
    EXPECT_FALSE(says("The secret key you copied may be gone"));
    QCoreApplication::processEvents();
    EXPECT_TRUE(window->isVisible());
}

TEST_F(SignOutView, whatCopyingTheKeySaysIsInSightInASmallWindow) {
    OnlyAdminChats chats;
    for (const char* name : {"Hiking club", "Family", "Neighbours", "Chess", "Garden", "Choir"})
        chats.titles.push_back({ChatTitle::Kind::named, name, 3});
    service->setOnlyAdminChats(chats);
    for (const int height : {640, 400}) {
        SCOPED_TRACE(height);
        open({360, height});
        openQuestion();
        ASSERT_TRUE(shows("Choir"));
        showKey();
        QTest::qWait(50);
        // The button at the lower edge, where what comes up under it is out of sight.
        const QQuickItem* button = window->activeFocusItem();
        QQuickItem* view = button->parentItem();
        while (!view->inherits("QQuickFlickable")) view = view->parentItem();
        const double space = view->height() - button->mapToItem(view, {0, button->height()}).y();
        const double y = view->property("contentY").toDouble() - space;
        ASSERT_GT(y, 0);
        view->setProperty("contentY", y);
        const auto length = [&] { return view->property("contentHeight").toDouble(); };
        const double before = length();
        press(Qt::Key_Space);
        ASSERT_TRUE(eventually([&] { return length() > before; }));
        const auto lines = items([](QQuickItem* item) {
            return item->property("text").toString().startsWith("Copied.");
        });
        ASSERT_EQ(lines.size(), 1u);
        EXPECT_TRUE(eventually([&] { return isWhole(lines.front()) && showsFocused(); }))
            << isWhole(lines.front()).message() << showsFocused().message();
        EXPECT_EQ(focused(), "Copy");
    }
}

TEST_F(SignOutView, theWindowStaysWhereTheAccountOrItsDataIsStillHere) {
    for (const bool hasFailed : {true, false}) {
        SCOPED_TRACE(hasFailed);
        test::Gate leaving;
        service->setAccounts({test::testAccount("alice")});
        open();
        leaving.shut();
        service->onSignOut([&] { leaving.pass(); });
        SignOutResult result;
        result.isRemoved = false;
        service->setSignOutResult(result);
        if (hasFailed) service->setSignOutFailure(Error(Error::Code::other, "no"));
        session->signOut();
        ASSERT_TRUE(eventually([&] { return leaving.holdsOne(); }));
        window->close();
        leaving.open();
        ASSERT_TRUE(shows(hasFailed ? "Family" : "Some of your data may still be"));
        QCoreApplication::processEvents();
        EXPECT_TRUE(window->isVisible());
        service->setSignOutFailure(std::nullopt);
        if (hasFailed) {
            leaving.shut();
            session->signOut();
            EXPECT_TRUE(shows("Keep Kannu open until it is done.")) << "the wish is of the time before";
            leaving.open();
            ASSERT_TRUE(shows("Signed out"));
        }
        window->close();
        EXPECT_FALSE(window->isVisible());
    }
}

TEST_F(SignOutView, aSignOutThatHangsCanBeClosedAnyway) {
    open();
    test::Gate leaving;
    leaving.shut();
    service->onSignOut([&] { leaving.pass(); });
    int ends = 0;
    QObject::connect(session.get(), &models::SessionModel::endWanted, [&] { ++ends; });
    session->signOut();
    ASSERT_TRUE(shows("Signing out"));
    EXPECT_FALSE(says("Close anyway"));
    window->setProperty("closeAnywayAfter", 200);
    ASSERT_TRUE(shows("Close anyway"));
    EXPECT_TRUE(says("your key and your messages may still be on this device"));
    ASSERT_TRUE(reach("Close anyway"));
    press(Qt::Key_Space);
    EXPECT_EQ(ends, 1);
    leaving.open();
    EXPECT_TRUE(hasNewKey());
}

TEST_F(SignOutView, thereIsNoYesBeforeTheChatsAreChecked) {
    open();
    openProfile();
    test::Gate checking;
    checking.shut();
    const int threads = QThreadPool::globalInstance()->maxThreadCount();
    QThreadPool::globalInstance()->setMaxThreadCount(1);
    QThreadPool::globalInstance()->start([&] { checking.pass(); });
    ASSERT_TRUE(reach("Sign out"));
    press(Qt::Key_Space);
    ASSERT_TRUE(shows("Checking your chats"));
    ASSERT_TRUE(eventually([&] { return focused() == "Cancel"; }));
    EXPECT_FALSE(reach("Sign out"));
    checking.open();
    QThreadPool::globalInstance()->setMaxThreadCount(threads);
    ASSERT_TRUE(eventually([&] { return !says("Checking your chats"); }));
    EXPECT_FALSE(says("You are the only admin"));
    EXPECT_TRUE(reach("Sign out"));
}

TEST_F(SignOutView, aChatThatCouldNotBeCheckedIsSaid) {
    OnlyAdminChats chats;
    chats.isComplete = false;
    service->setOnlyAdminChats(chats);
    open();
    openQuestion();
    EXPECT_TRUE(shows("Kannu could not check in every chat"));
}

TEST_F(SignOutView, cancelAndEscapeKeepTheAccount) {
    open();
    for (const Qt::Key answer : {Qt::Key_Space, Qt::Key_Escape}) {
        openQuestion();
        press(answer);
        EXPECT_TRUE(eventually([&] { return !says("Sign out of this device?"); }));
    }
    EXPECT_EQ(session->phase(), Phase::Ready);
    EXPECT_TRUE(service->signedOut().empty());
}

TEST_F(SignOutView, theSecretKeyIsThereOnlyWhileAskedFor) {
    open();
    for (const bool isInQuestion : {false, true}) {
        isInQuestion ? openQuestion() : openProfile();
        EXPECT_FALSE(says(key));
        ASSERT_TRUE(reach("Show secret key"));
        press(Qt::Key_Space);
        ASSERT_TRUE(shows(key));
        QGuiApplication::clipboard()->clear();
        ASSERT_TRUE(reach("Hide"));
        press(Qt::Key_Backtab);
        EXPECT_EQ(focused(), "Copy");
        press(Qt::Key_Space);
        EXPECT_EQ(QGuiApplication::clipboard()->text(), key);
        EXPECT_EQ(QGuiApplication::clipboard()->mimeData()->data("x-kde-passwordManagerHint"),
                  "secret");
        ASSERT_TRUE(reach("Hide"));
        press(Qt::Key_Space);
        EXPECT_FALSE(says(key));
        EXPECT_EQ(focused(), "Show secret key");

        press(Qt::Key_Space);
        ASSERT_TRUE(shows(key));
        const auto sections = items([](QQuickItem* item) {
            return item->property("model").value<models::SecretKeyModel*>() != nullptr;
        });
        ASSERT_EQ(sections.size(), 1u);
        const QPointer model = sections.front()->property("model").value<models::SecretKeyModel*>();
        ASSERT_EQ(model->secretKey(), key);
        press(Qt::Key_Escape);
        EXPECT_TRUE(eventually([&] { return !says("Secret key"); }));
        EXPECT_TRUE(!model || model->secretKey().isEmpty()) << "it stays in memory";
    }
    openProfile();
    EXPECT_FALSE(says(key)) << "it stays from the time before";
}

TEST_F(SignOutView, aSignOutCutShortAsksBeforeTheChats) {
    service->setUnreadSignOut(SignOutResult::interrupted());
    open();
    ASSERT_TRUE(shows("Signing out did not finish"));
    EXPECT_FALSE(says("Family"));
    ASSERT_TRUE(eventually([&] { return focused() == "Stay signed in"; }));
    press(Qt::Key_Space);
    EXPECT_TRUE(shows("Family"));
    EXPECT_TRUE(service->signedOut().empty());

    object.reset();
    service->setUnreadSignOut(SignOutResult::interrupted());
    open();
    ASSERT_TRUE(shows("Signing out did not finish"));
    ASSERT_TRUE(reach("Sign out"));
    press(Qt::Key_Space);
    EXPECT_TRUE(hasNewKey());
    EXPECT_EQ(service->signedOut(), std::vector<std::string>{"alice"});
}

TEST_F(SignOutView, eachThingLeftHasItsSentence) {
    struct Case {
        std::function<void(SignOutResult&)> set;
        const char* sentence;
    };
    const Case cases[] = {
        {[](auto& result) { result.groupsNotLeft = 3; }, "3 chats still list you as a member. You"},
        {[](auto& result) { result.groupsOfOtherDevice = 1; }, "because another device of yours is in it."},
        {[](auto& result) { result.groupsOfOtherDevice = 2; }, "because another device of yours is in them."},
        {[](auto& result) { result.areGroupsUnsure = true; }, "whether every chat heard"},
        {[](auto& result) { result.isSharingUntold = true; }, "no longer share your location"},
        {[](auto& result) { result.isKeyPackageLeft = true; }, "A relay may still offer your key"},
        {[](auto& result) { result.areDevicesNotReached = true; }, "could not reach your other"},
        {[](auto& result) { result.isRemoved = false; }, "Some of your data may still be"},
    };
    for (const Case& left : cases) {
        SCOPED_TRACE(left.sentence);
        service->setAccounts({test::testAccount("alice")});
        SignOutResult result;
        left.set(result);
        service->setSignOutResult(result);
        open();
        session->signOut();
        ASSERT_TRUE(shows("Signed out"));
        EXPECT_TRUE(says(left.sentence));
        int sentences = 0;
        for (const Case& other : cases) sentences += says(other.sentence);
        EXPECT_EQ(sentences, 1);
        if (!result.isRemoved) EXPECT_TRUE(says(session->storageFolder()));
        object.reset();
    }
}

TEST_F(SignOutView, theButtonIsWholeUnderSentencesHigherThanTheWindow) {
    SignOutResult result;
    result.groupsNotLeft = result.groupsOfOtherDevice = 2;
    result.areGroupsUnsure = result.isSharingUntold = true;
    result.isKeyPackageLeft = result.areDevicesNotReached = true;
    result.isRemoved = false;
    service->setSignOutResult(result);
    open({360, 400});
    session->signOut();
    ASSERT_TRUE(shows("Signed out"));
    ASSERT_TRUE(eventually([&] { return focused() == "OK"; })) << focused().toStdString();
    ASSERT_TRUE(eventually([&] {
        return !items([](QQuickItem* item) {
                    return item->inherits("QQuickFlickable") &&
                           item->property("contentHeight").toDouble() > item->height();
                }).empty();
    }));
    EXPECT_TRUE(eventually([&] { return bool(showsFocused()); })) << showsFocused().message();
}

TEST_F(SignOutView, anotherKeyIsUsedByKeyboardAlone) {
    open();
    openOtherKey();
    EXPECT_FALSE(says("Sign out of this device?"));
    press(Qt::Key_Return);
    EXPECT_FALSE(reach("Use this key")) << "there is no key yet";
    press(Qt::Key_Escape);
    ASSERT_TRUE(eventually([&] { return !says("Kannu has one key at a time."); }));

    openOtherKey();
    const std::pair<QString, const char*> refused[] = {
        {"npub1mia", "That is not a secret key. It starts with nsec1."},
        {key, "This key is already on this device."},
    };
    for (const auto& [text, reason] : refused) {
        type(text);
        EXPECT_FALSE(says("That is not a secret key.")) << "it stays while another is typed";
        press(Qt::Key_Return);
        ASSERT_TRUE(shows(reason));
        EXPECT_TRUE(isInKeyField());
    }
    EXPECT_TRUE(service->signedOut().empty());

    type("nsec1other");
    ASSERT_TRUE(reach("Use this key"));
    press(Qt::Key_Space);
    ASSERT_TRUE(shows("Checking your key"));
    EXPECT_EQ(service->signedOut(), std::vector<std::string>{"alice"});
    EXPECT_EQ(service->signIns(), 1);
}

TEST_F(SignOutView, aKeyAcceptedAfterCancellingChangesNothing) {
    open();
    openOtherKey();
    ASSERT_TRUE(eventually([&] { return !says("Checking your chats"); }));
    type("nsec1other");
    test::Gate checking;
    checking.shut();
    const int threads = QThreadPool::globalInstance()->maxThreadCount();
    QThreadPool::globalInstance()->setMaxThreadCount(1);
    QThreadPool::globalInstance()->start([&] { checking.pass(); });
    press(Qt::Key_Return);
    press(Qt::Key_Escape);
    checking.open();
    QThreadPool::globalInstance()->waitForDone();
    QThreadPool::globalInstance()->setMaxThreadCount(threads);
    ASSERT_TRUE(eventually([&] { return !says("Kannu has one key at a time."); }));
    QTest::qWait(50);
    EXPECT_EQ(session->phase(), Phase::Ready);
    EXPECT_TRUE(service->signedOut().empty());
}

TEST_F(SignOutView, theWindowClosesOnceTheOtherKeysSignInHasBegun) {
    for (const bool hasFailed : {false, true}) {
        SCOPED_TRACE(hasFailed);
        service->setAccounts({test::testAccount("alice")});
        if (hasFailed) service->setSignInFailure(Error(Error::Code::other, "no"));
        open();
        test::Gate signingIn;
        signingIn.shut();
        service->onSignIn([&] { signingIn.pass(); });
        openOtherKey();
        type("nsec1other");
        press(Qt::Key_Return);
        ASSERT_TRUE(eventually([&] { return signingIn.holdsOne(); }));
        window->close();
        EXPECT_TRUE(shows("Kannu closes by itself once it is done."));
        EXPECT_TRUE(window->isVisible());
        signingIn.open();
        if (hasFailed) {
            EXPECT_TRUE(shows("Something went wrong: no"));
            QCoreApplication::processEvents();
            EXPECT_TRUE(window->isVisible());
        } else {
            EXPECT_TRUE(eventually([&] { return !window->isVisible(); }));
            EXPECT_EQ(session->phase(), Phase::SigningIn);
        }
        service->onSignIn({});
    }
}

TEST(Gate, letsGoWhoeverItHoldsAsItEnds) {
    auto gate = std::make_unique<test::Gate>();
    gate->shut();
    const auto passed = std::async(std::launch::async, [held = gate.get()] { held->pass(); });
    ASSERT_TRUE(eventually([&] { return gate->holdsOne(); }));
    gate.reset();
    EXPECT_EQ(passed.wait_for(std::chrono::seconds(5)), std::future_status::ready);
}

TEST_F(SignOutView, theArrowKeysScrollAQuestionHigherThanTheWindow) {
    OnlyAdminChats chats;
    for (int i = 0; i < 20; ++i)
        chats.titles.push_back({ChatTitle::Kind::named, "Chat " + std::to_string(i), 3});
    service->setOnlyAdminChats(chats);
    open({560, 400});
    openQuestion();
    ASSERT_TRUE(shows("Chat 19"));
    const auto isInSight = [&](const QString& text) {
        const std::function<QQuickItem*(QQuickItem*)> find = [&](QQuickItem* in) -> QQuickItem* {
            if (in->isVisible() && in->property("text").toString() == text) return in;
            for (QQuickItem* child : in->childItems())
                if (QQuickItem* found = find(child)) return found;
            return nullptr;
        };
        const QQuickItem* item = find(window->contentItem());
        return item && item->mapToScene({0, 0}).y() < window->height() - 80;
    };
    EXPECT_TRUE(eventually([&] { return !isInSight("Chat 19"); }));
    for (int i = 0; i < 12; ++i) {
        press(Qt::Key_Down);
        EXPECT_EQ(focused(), "Cancel") << i;
    }
    EXPECT_TRUE(eventually([&] { return isInSight("Chat 19"); }));
    EXPECT_EQ(focused(), "Cancel");
}

}  // namespace
}  // namespace kannu
