#include "rooms_window.h"

// The question before a guest room ends. ctest runs it once in each style.
namespace kannu {
namespace {

using test::eventually;
using test::longName;

const char* const question = "End the guest room?";

class LeavingButton : public test::RoomsWindow {
protected:
    // Of a guest room, in that group.
    std::size_t endsSent(const std::string& group) const {
        const auto events = service->sentEvents();
        return std::count_if(events.begin(), events.end(), [&](const auto& event) {
            return event.groupId == group && event.kind == GuestRoomNotice::closedKind;
        });
    }
    QString guestRoom() const { return session->guestRooms()->joinedGroupId(); }
    bool isAsking() const {
        return !items([](QQuickItem* item) { return textOf(item) == question; }).empty();
    }
    // In the group's guest room, with a guest and no other member.
    void openRoom(QSize size = {960, 640}) {
        open(size);
        letGuestsCome({"Ann"});
        ASSERT_TRUE(eventually([&] { return session->guestRooms()->leavingEndsRoom(); }));
    }
    void letAMemberJoin() {
        const auto opened = session->guestRooms()->rooms()->state().open.at("hiking");
        auto& mia = visitors["Mia"] = std::make_unique<GuestRoomCall>(
            std::make_shared<test::FakeCallEngine>(),
            [this] { return std::make_shared<test::FakeGuestRoomTransport>(relay); });
        mia->join(*GuestRoom::open(opened.code, opened.secret), GuestRoomCall::Role::host, "Mia");
        ASSERT_TRUE(eventually([&] { return !session->guestRooms()->leavingEndsRoom(); }));
    }
    // Another member's, in the group.
    void announceRoom(const std::string& group) {
        const GuestKey key = GuestKey::make();
        const auto notice = GuestRoomNotice::open(GuestRoom::codeOf(key), key.secretHex());
        GroupMessage message;
        message.id = "room";
        message.senderId = "mia";
        message.kind = notice.kind();
        message.content = notice.content();
        message.sentAt = static_cast<Timestamp>(QDateTime::currentSecsSinceEpoch());
        service->pushEvent(GroupEvent{"alice", group, message});
        ASSERT_TRUE(eventually([&] {
            return session->guestRooms()->links().contains(QString::fromStdString(group));
        }));
    }
    void ask(const QString& button) {
        ASSERT_TRUE(reach(button));
        press(Qt::Key_Space);
        ASSERT_TRUE(eventually([&] { return isAsking(); }));
        ASSERT_EQ(focused(), "Cancel");
    }
    void confirm(const QString& ending) {
        press(Qt::Key_Tab);
        ASSERT_EQ(focused(), ending);
        press(Qt::Key_Space);
        ASSERT_TRUE(eventually([&] { return !isAsking(); }));
    }
};

TEST_F(LeavingButton, asksBeforeLeavingEndsTheRoom) {
    for (const QSize size : {QSize(960, 640), QSize(360, 400)}) {
        SCOPED_TRACE(size.width());
        openRoom(size);
        const std::size_t before = endsSent("hiking");
        for (const Qt::Key key : {Qt::Key_Escape, Qt::Key_Space}) {
            ask("Leave");
            press(key);
            ASSERT_TRUE(eventually([&] { return !isAsking(); }));
            EXPECT_EQ(focused(), "Leave");
        }
        QCoreApplication::processEvents();
        EXPECT_EQ(guestRoom(), "hiking");
        EXPECT_EQ(endsSent("hiking"), before);

        ask("Leave");
        confirm("End the room");
        EXPECT_TRUE(eventually([&] { return guestRoom().isEmpty(); }));
        EXPECT_TRUE(eventually([&] { return endsSent("hiking") == before + 1; }));
        visitors.clear();
        object.reset();
    }
}

TEST_F(LeavingButton, asksBeforeAnotherRoomEndsIt) {
    struct Case {
        const char* button;
        const char* ending;
        bool isAnnounced;
        bool isVoice;
    };
    for (const Case& other : {Case{"Join", "End the room and join", false, true},
                              Case{"Make a guest room", "End the room and make one", false, false},
                              Case{"Join", "End the room and join", true, false}}) {
        SCOPED_TRACE(testing::Message() << other.button << " " << other.isVoice);
        openRoom();
        const std::size_t before = endsSent("hiking");
        if (other.isAnnounced) announceRoom("family");
        openChat("Family", "family");
        ASSERT_TRUE(eventually([&] { return says(other.button); }));
        const auto isInOther = [&] {
            return (other.isVoice ? session->voiceRoom()->joinedGroupId() : guestRoom()) ==
                   "family";
        };
        // The voice room's Join stands before the guest room's.
        ASSERT_TRUE(reach(other.button));
        if (other.isAnnounced) {
            press(Qt::Key_Tab);
            ASSERT_TRUE(reach(other.button));
        }
        ask(other.button);
        press(Qt::Key_Escape);
        ASSERT_TRUE(eventually([&] { return !isAsking(); }));
        EXPECT_EQ(guestRoom(), "hiking");
        EXPECT_FALSE(isInOther());

        ask(other.button);
        confirm(other.ending);
        EXPECT_TRUE(eventually(isInOther));
        EXPECT_NE(guestRoom(), "hiking");
        EXPECT_TRUE(eventually([&] { return endsSent("hiking") == before + 1; }));
        if (other.isVoice)
            session->voiceRoom()->leave();
        else
            session->guestRooms()->leave();
        visitors.clear();
        object.reset();
    }
}

TEST_F(LeavingButton, anEarlierYesCountsNoMore) {
    openRoom();
    openChat("Family", "family");
    ask("Join");
    confirm("End the room and join");
    ASSERT_TRUE(eventually([&] { return session->voiceRoom()->joinedGroupId() == "family"; }));
    session->voiceRoom()->leave();
    ASSERT_TRUE(eventually([&] { return session->voiceRoom()->joinedGroupId().isEmpty(); }));

    session->guestRooms()->make("hiking");
    ASSERT_TRUE(eventually([&] { return session->guestRooms()->leavingEndsRoom(); }));
    ask("Join");
    press(Qt::Key_Escape);
    ASSERT_TRUE(eventually([&] { return !isAsking(); }));
    QCoreApplication::processEvents();
    EXPECT_EQ(guestRoom(), "hiking");
    EXPECT_TRUE(session->voiceRoom()->joinedGroupId().isEmpty());
}

TEST_F(LeavingButton, asksNothingWhereAnotherMemberIsThere) {
    openRoom();
    letAMemberJoin();
    ASSERT_TRUE(reach("Leave"));
    press(Qt::Key_Space);
    EXPECT_TRUE(eventually([&] { return guestRoom().isEmpty(); }));
    EXPECT_FALSE(isAsking());
}

TEST_F(LeavingButton, takesTheQuestionBackAsAnotherMemberJoins) {
    openRoom();
    ask("Leave");
    letAMemberJoin();
    EXPECT_TRUE(eventually([&] { return !isAsking(); }));
    QCoreApplication::processEvents();
    EXPECT_EQ(guestRoom(), "hiking");
    EXPECT_EQ(focused(), "Leave");
}

TEST_F(LeavingButton, takesTheQuestionBackAsTheRoomCannotBeJoined) {
    openRoom();
    openChat("Family", "family");
    ask("Join");
    Conversation removed = conversations["family"];
    removed.canSend = false;
    service->pushConversation(removed);
    EXPECT_TRUE(eventually([&] { return !isAsking(); }));
    QCoreApplication::processEvents();
    EXPECT_EQ(guestRoom(), "hiking");
    EXPECT_TRUE(session->voiceRoom()->joinedGroupId().isEmpty());
}

TEST_F(LeavingButton, endAsksNothing) {
    openRoom();
    ASSERT_TRUE(reach("End"));
    press(Qt::Key_Space);
    EXPECT_TRUE(eventually([&] { return guestRoom().isEmpty(); }));
    EXPECT_FALSE(isAsking());
    EXPECT_TRUE(eventually([&] { return endsSent("hiking") == 1; }));
}

}  // namespace
}  // namespace kannu
