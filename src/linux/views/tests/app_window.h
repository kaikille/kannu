#pragma once

#include <gtest/gtest.h>

#include <QAccessible>
#include <QCoreApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest/qtestkeyboard.h>

#include <algorithm>

#include "eventually.h"
#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "fake_talk_key.h"
#include "kannu/models/call_choices_model.h"
#include "kannu/models/session_model.h"
#include "shared_call_engine.h"

namespace kannu::test {

// The app's window over a fake chat service, driven by keyboard, on the offscreen platform.
class AppWindow : public ::testing::Test {
protected:
    virtual std::unique_ptr<models::SessionModel> makeSession() {
        return std::make_unique<models::SessionModel>([this] { return service; },
                                                      std::chrono::milliseconds(5));
    }

    void open(QSize size = {960, 640}) {
        object.reset();
        session = makeSession();
        QQmlComponent component(&qml);
        component.loadFromModule("Kannu.Views", "Main");
        object.reset(component.createWithInitialProperties(
            {{"session", QVariant::fromValue(session.get())}}));
        window = qobject_cast<QQuickWindow*>(object.get());
        ASSERT_NE(window, nullptr) << component.errorString().toStdString();
        window->resize(size);
        window->requestActivate();
        ASSERT_TRUE(eventually([&] {
            return window->isActive() && session->phase() == KannuEnums::Phase::Ready;
        }));
    }

    static Chat chat(const std::string& id, const std::string& name) {
        Chat chat;
        chat.id = id;
        chat.title = {ChatTitle::Kind::named, name, 3};
        return chat;
    }

    // What a button or a row is called on the screen, or else to a screen reader.
    static QString textOf(QQuickItem* item) {
        const QString text = item->property("text").toString();
        if (!text.isEmpty()) return text;
        const auto* content = item->property("contentItem").value<QQuickItem*>();
        if (content && !content->property("text").toString().isEmpty())
            return content->property("text").toString();
        QAccessibleInterface* read = QAccessible::queryAccessibleInterface(item);
        return read ? read->text(QAccessible::Name) : QString();
    }
    // Every item on the screen that fits, or also those that are hidden.
    std::vector<QQuickItem*> items(const std::function<bool(QQuickItem*)>& fits,
                                   bool withHidden = false) const {
        std::vector<QQuickItem*> found;
        const std::function<void(QQuickItem*)> read = [&](QQuickItem* item) {
            if (!withHidden && (!item->isVisible() || item->opacity() == 0)) return;
            if (fits(item)) found.push_back(item);
            for (QQuickItem* child : item->childItems()) read(child);
        };
        read(window->contentItem());
        return found;
    }
    QStringList texts() const {
        QStringList found;
        for (QQuickItem* item : items([](QQuickItem* item) {
                 return !item->property("text").toString().isEmpty();
             }))
            found << item->property("text").toString();
        return found;
    }
    bool says(const QString& part) const { return !texts().filter(part).isEmpty(); }
    bool shows(const QString& part) const {
        return eventually([&] { return says(part); });
    }

    QString focused() const {
        QQuickItem* item = window->activeFocusItem();
        return item && item->isVisible() ? textOf(item) : QString();
    }
    // Whether every view that scrolls shows the whole of what has the keyboard, and none is past
    // its end.
    ::testing::AssertionResult showsFocused() const {
        const QQuickItem* item = window->activeFocusItem();
        if (!item) return ::testing::AssertionFailure() << "nothing has the keyboard";
        return isWhole(item, focused());
    }
    // The same of any item.
    static ::testing::AssertionResult isWhole(const QQuickItem* item, const QString& called = {}) {
        const std::string name =
            (called.isEmpty() ? item->property("text").toString() : called).toStdString();
        for (QQuickItem* view = item->parentItem(); view; view = view->parentItem()) {
            if (!view->inherits("QQuickFlickable") || view->inherits("QQuickListView")) continue;
            const double y = view->property("contentY").toDouble();
            const double end = std::max(
                0.0, view->property("contentHeight").toDouble() - view->height());
            if (y < 0 || y > end + 0.5)
                return ::testing::AssertionFailure()
                       << name << ": scrolled to " << y << " of " << end;
            const QRectF at = item->mapRectToItem(view, {0, 0, item->width(), item->height()});
            if (at.top() < -0.5 || at.bottom() > view->height() + 0.5)
                return ::testing::AssertionFailure() << name << ": from " << at.top() << " to "
                                                     << at.bottom() << " in " << view->height();
        }
        return ::testing::AssertionSuccess();
    }

    void press(Qt::Key key) { QTest::keyClick(window, key); }
    void type(const QString& text) {
        for (const QChar letter : text) QTest::keyClick(window, letter.toLatin1());
    }
    // Moves the keyboard to the button of that text.
    ::testing::AssertionResult reach(const QString& text) {
        QStringList passed;
        for (int i = 0; i < 40; ++i) {
            if (focused() == text) return ::testing::AssertionSuccess();
            press(Qt::Key_Tab);
            QCoreApplication::processEvents();
            passed << focused();
        }
        return ::testing::AssertionFailure() << text.toStdString() << " is not among "
                                             << passed.join(", ").toStdString();
    }

    std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
    QTemporaryDir folder;
    FakeTalkKey* const talkKey = new FakeTalkKey();
    // Of the tests of the microphone.
    const std::shared_ptr<FakeCallEngine> testEngine = std::make_shared<FakeCallEngine>();
    models::CallChoicesModel choices{
        std::unique_ptr<models::TalkKey>(talkKey), folder.filePath("call-choices.ini"),
        std::chrono::milliseconds(500),
        [this] { return std::make_unique<SharedCallEngine>(testEngine); }};
    std::unique_ptr<models::SessionModel> session;
    QQmlEngine qml;
    std::unique_ptr<QObject> object;
    QQuickWindow* window = nullptr;
};

}  // namespace kannu::test
