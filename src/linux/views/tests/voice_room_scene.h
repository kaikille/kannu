#pragma once

#include <gtest/gtest.h>

#include <QDateTime>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>

#include "eventually.h"
#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "kannu/models/voice_room_model.h"

namespace kannu::test {

// Alice in the voice room of a group, for the views of that room, in a window of the offscreen
// platform.
class VoiceRoomScene : public ::testing::Test {
protected:
    void SetUp() override {
        service->setMembers({"alice", "bob", "mia", "zoe"}, "group");
        voice.join("group");
        ASSERT_TRUE(eventually([&] { return voice.joinedGroupId() == "group"; }));
    }

    // Lets a member's device join, and gives the link to it.
    std::string join(const std::string& accountId) {
        const std::size_t before = engine->offered().size();
        signal(accountId, CallSignal::join());
        EXPECT_TRUE(eventually([&] { return engine->offered().size() == before + 1; }));
        return engine->offered().back();
    }
    // Once the member's device shares its screen.
    void watch(const std::string& accountId) {
        EXPECT_TRUE(eventually([&] {
            for (const auto& row : voice.participantRows().rows())
                if (row.id.accountId == accountId && row.isSharingScreen)
                    voice.watchScreen(QString::fromStdString(accountId),
                                      QString::fromStdString(row.id.sessionId));
            return voice.isWatching();
        }));
    }
    void signal(const std::string& accountId, const CallSignal& signal) {
        GroupMessage message;
        message.id = "signal-" + std::to_string(++signals_);
        message.senderId = accountId;
        message.kind = signal.kind();
        message.content = signal.content("00000000000000b0");
        message.sentAt = static_cast<Timestamp>(QDateTime::currentSecsSinceEpoch());
        service->pushEvent(GroupEvent{"alice", "group", message});
    }

    std::unique_ptr<QQuickItem> make(const char* view, QVariantMap properties) {
        properties["voice"] = QVariant::fromValue(&voice);
        keeper = add("KeyboardKeeper", {});
        std::unique_ptr<QQuickItem> made = add(view, properties);
        window.show();
        window.requestActivate();
        EXPECT_TRUE(eventually([&] { return window.isActive(); }));
        return made;
    }

    std::unique_ptr<QQuickItem> add(const char* view, const QVariantMap& properties) {
        QQmlComponent component(&qml, "Kannu.Views", view);
        std::unique_ptr<QQuickItem> made(
            qobject_cast<QQuickItem*>(component.createWithInitialProperties(properties)));
        EXPECT_TRUE(made) << component.errorString().toStdString();
        if (made) made->setParentItem(window.contentItem());
        return made;
    }

    std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
    std::shared_ptr<FakeCallEngine> engine = std::make_shared<FakeCallEngine>();
    models::VoiceRoomModel voice{testAccount("alice"), service, engine};
    QQmlEngine qml;
    QQuickWindow window;
    std::unique_ptr<QQuickItem> keeper;

private:
    int signals_ = 0;
};

}  // namespace kannu::test
