#pragma once

#include <QDateTime>

#include <algorithm>

#include "app_window.h"
#include "fake_call_engine.h"
#include "fake_guest_room_transport.h"
#include "kannu/guest_room_call.h"
#include "kannu/guest_rooms.h"
#include "kannu/models/guest_rooms_model.h"
#include "kannu/models/voice_room_model.h"

namespace kannu::test {

inline const char* const longName =
    "The Saturday morning hiking club of northern Uusimaa and friends";

// The app's window with two chats, whose voice rooms and guest rooms work over fakes.
class RoomsWindow : public AppWindow {
protected:
    RoomsWindow() {
        service->setAccounts({testAccount("alice")});
        service->setChats({chat("family", "Family"), chat("hiking", longName)});
        for (const char* group : {"family", "hiking"}) {
            Conversation conversation;
            conversation.title = {ChatTitle::Kind::named, group, 3};
            conversation.memberCount = 3;
            conversation.canSend = conversation.canInvite = true;
            conversation.messages = {message(std::string("first in ") + group)};
            service->setConversation(group, conversation);
            conversations[group] = conversation;
            service->setMembers({"alice", "bob", "mia", "zoe", "leo", "eve", "dan", "kim"}, group);
        }
    }

    std::unique_ptr<models::SessionModel> makeSession() override {
        models::SessionModel::GuestRoomsFactory makeGuestRooms;
        if (hasGuestRooms)
            makeGuestRooms = [this](const Account& account, std::shared_ptr<ChatService> chats,
                                    std::shared_ptr<VoiceRoom> voice) {
                auto call = std::make_shared<GuestRoomCall>(guestEngine, [this] {
                    return std::make_shared<FakeGuestRoomTransport>(relay);
                });
                return std::make_shared<GuestRooms>(account, std::move(chats), std::move(call),
                                                    std::move(voice));
            };
        return std::make_unique<models::SessionModel>(
            [this] { return service; }, std::chrono::milliseconds(5), [this] { return engine; },
            std::move(makeGuestRooms), devices, &choices);
    }

    static ChatMessage message(const std::string& text) {
        ChatMessage message;
        message.id = text;
        message.senderId = message.senderName = "Mia";
        message.content = text;
        return message;
    }

    bool showsList() const { return says("Chats"); }
    // By its newest message.
    bool showsChat(const QString& name) const { return says("first in " + name); }
    // The chat whose row has the keyboard. After its name a row says who is in the voice room.
    QString focusedChat() const { return focused().section(". ", 0, 0); }
    // From the list, whose rows the arrow keys go through.
    void openChat(const QString& row, const QString& name) {
        ASSERT_TRUE(eventually([&] { return showsList() && says(row); }));
        const auto isOnRow = [&] {
            return focusedChat() == "Family" || focusedChat() == longName;
        };
        for (int i = 0; i < 20 && !isOnRow(); ++i) press(Qt::Key_Tab);
        ASSERT_TRUE(isOnRow()) << "no way to the chats";
        if (focusedChat() != row) press(row == longName ? Qt::Key_Down : Qt::Key_Up);
        ASSERT_EQ(focusedChat(), row);
        EXPECT_TRUE(window->activeFocusItem()->property("visualFocus").toBool());
        press(Qt::Key_Space);
        ASSERT_TRUE(eventually([&] { return showsChat(name); }));
    }
    QString draft() const {
        const auto fields = items([](QQuickItem* item) {
            return item->property("placeholderText").toString() == "Message";
        });
        return fields.empty() ? "none" : fields.front()->property("text").toString();
    }
    bool isWriting() const {
        QQuickItem* item = window->activeFocusItem();
        return item && item->property("placeholderText").toString() == "Message";
    }
    void joinRoom(const QString& group) {
        auto* voice = session->voiceRoom();
        voice->join(group);
        ASSERT_TRUE(eventually([&] { return voice->joinedGroupId() == group; }));
    }
    // From another member's device in the voice room of the group.
    void signal(const std::string& person, const CallSignal& signal,
                const std::string& group = "hiking") {
        GroupMessage message;
        message.id = "signal " + std::to_string(++signals_);
        message.senderId = person;
        message.kind = signal.kind();
        message.content = signal.content("00000000000000b0");
        message.sentAt = static_cast<Timestamp>(QDateTime::currentSecsSinceEpoch());
        service->pushEvent(GroupEvent{"alice", group, message});
    }
    // Seven, who all share their screens.
    void letPeopleJoin() {
        for (const char* person : {"bob", "mia", "zoe", "leo", "eve", "dan", "kim"}) {
            const std::size_t before = engine->offered().size();
            signal(person, CallSignal::join());
            ASSERT_TRUE(eventually([&] { return engine->offered().size() == before + 1; }));
            engine->reportScreen(true, engine->offered().back());
        }
        ASSERT_TRUE(eventually([&] {
            const auto& rows = session->voiceRoom()->participantRows().rows();
            return rows.size() == 7 && std::all_of(rows.begin(), rows.end(), [](const auto& row) {
                       return row.isSharingScreen;
                   });
        }));
    }
    void watch(const std::string& person) {
        auto* voice = session->voiceRoom();
        for (const auto& row : voice->participantRows().rows())
            if (row.id.accountId == person)
                voice->watchScreen(QString::fromStdString(person),
                                   QString::fromStdString(row.id.sessionId));
        ASSERT_TRUE(eventually([&] { return voice->isWatching(); }));
    }

    // Makes a guest room in the group, with a guest of each name.
    void letGuestsCome(const std::vector<std::string>& names) {
        auto* guests = session->guestRooms();
        guests->make("hiking");
        ASSERT_TRUE(eventually([&] {
            return guests->joinedGroupId() == "hiking" && !guests->isWorking();
        }));
        const QString link = guests->links().value("hiking").toString();
        const GuestRoom room =
            GuestRoom::open(*GuestRoomCode::read(link.section('#', -1).toStdString()));
        for (const std::string& name : names) {
            visitors[name] = std::make_unique<GuestRoomCall>(
                std::make_shared<FakeCallEngine>(),
                [this] { return std::make_shared<FakeGuestRoomTransport>(relay); });
            visitors[name]->join(room, GuestRoomCall::Role::guest, name);
        }
        ASSERT_TRUE(eventually([&] {
            return guests->participants()->count() == static_cast<int>(names.size());
        }));
    }
    // Whatever the app has, which Configuration::showsGuestRooms says.
    bool hasGuestRooms = true;
    // Of a test that has some, which ends the session before them.
    models::AudioDevicesModel* devices = nullptr;
    std::map<std::string, Conversation> conversations;
    std::map<std::string, std::unique_ptr<GuestRoomCall>> visitors;
    std::shared_ptr<FakeCallEngine> engine = std::make_shared<FakeCallEngine>();
    std::shared_ptr<FakeCallEngine> guestEngine = std::make_shared<FakeCallEngine>();
    std::shared_ptr<FakeGuestRelay> relay = std::make_shared<FakeGuestRelay>();

private:
    int signals_ = 0;
};

}  // namespace kannu::test
