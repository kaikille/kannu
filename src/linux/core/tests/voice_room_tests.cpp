#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <barrier>
#include <chrono>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "fake_uptime.h"
#include "gate.h"
#include "kannu/voice_room.h"
#include "sound_watch.h"

// The voice room's rules against a fake engine and a fake group, as VoiceRoomTests.swift has
// them. Alice ranks below Bob and Bob below Carol, as their account names do.
namespace kannu {

void PrintTo(const CallPeer& peer, std::ostream* out) {
    *out << peer.accountId << "/" << peer.sessionId;
}

namespace {

using namespace std::chrono_literals;

const std::string group = "group";
const CallPeer bob{"bob", "00000000000000b0"};
const CallPeer carol{"carol", "00000000000000c0"};

bool eventually(const std::function<bool()>& condition) {
    for (int i = 0; i < 6000; ++i) {
        if (condition()) return true;
        std::this_thread::sleep_for(5ms);
    }
    return condition();
}

std::string hex(unsigned long long value) {
    char out[17];
    std::snprintf(out, sizeof out, "%016llx", value);
    return out;
}

// One account's room with its fakes. Events are delivered as the account's own Marmot would
// deliver them.
class Room {
public:
    explicit Room(const std::string& account = "alice", bool joined = true,
                  std::chrono::milliseconds connectTimeout = 30s,
                  std::chrono::milliseconds pauseCheck = 5s)
        : Room(account, joined, timing(connectTimeout, pauseCheck)) {}

    Room(const std::string& account, bool joined, const VoiceRoom::Timing& timing) {
        const unsigned long long first = account == "alice" ? 0xa0 : 0xc5;
        me = {account, hex(first)};
        service->setMembers({"alice", "bob", "carol"}, group);
        auto next = std::make_shared<unsigned long long>(first);
        auto ids = std::make_shared<std::mutex>();
        model = std::make_unique<VoiceRoom>(
            test::testAccount(account), service, engine, timing, [clock = clock] { return clock->load(); },
            [next, ids] {
                std::lock_guard lock(*ids);
                return hex((*next)++);
            },
            [uptime = uptime] { return uptime->read(); });
        if (joined) {
            model->join(group);
            EXPECT_EQ(model->state().joinedGroupId, std::optional<std::string>(group));
        }
    }

    void receive(const CallSignal& signal, const CallPeer& from,
                 std::optional<Timestamp> sentAt = std::nullopt) {
        GroupMessage message;
        message.id = "event-" + std::to_string(nextEvent_++);
        message.senderId = from.accountId;
        message.kind = signal.kind();
        message.content = signal.content(from.sessionId);
        message.sentAt = sentAt.value_or(now);
        service->pushEvent(GroupEvent{me.accountId, group, message});
    }

    // The first event of a kind this device sent, once it has sent one.
    std::optional<ParsedCallSignal> sent(std::uint64_t kind) {
        std::optional<ParsedCallSignal> found;
        eventually([&] {
            for (const auto& event : service->sentEvents())
                if (event.kind == kind) {
                    found = CallSignal::parse(event.kind, event.content);
                    return true;
                }
            return false;
        });
        return found;
    }

    std::vector<std::string> sentContents(std::uint64_t kind) {
        std::vector<std::string> contents;
        for (const auto& event : service->sentEvents())
            if (event.kind == kind) contents.push_back(event.content);
        return contents;
    }

    // The session of each join this device sent.
    std::vector<std::string> joins() {
        std::vector<std::string> sessions;
        for (const auto& event : service->sentEvents())
            if (auto parsed = CallSignal::parse(event.kind, event.content);
                parsed && parsed->signal.type == CallSignal::Type::join)
                sessions.push_back(parsed->session);
        return sessions;
    }

    // The engine's name for the link this device offered to another, once it has.
    std::optional<std::string> engineLink(const CallPeer& peer) {
        std::optional<std::string> found;
        eventually([&] {
            for (const auto& event : service->sentEvents()) {
                auto parsed = CallSignal::parse(event.kind, event.content);
                if (parsed && parsed->signal.type == CallSignal::Type::offer &&
                    parsed->signal.to == peer && parsed->signal.sdp.rfind("offer:", 0) == 0) {
                    found = parsed->signal.sdp.substr(6);
                    return true;
                }
            }
            return false;
        });
        return found;
    }

    std::vector<std::optional<CallLinkState>> links() {
        std::vector<std::optional<CallLinkState>> states;
        for (const auto& participant : model->state().participants)
            states.push_back(participant.link);
        return states;
    }

    std::vector<CallPeer> participants() {
        std::vector<CallPeer> peers;
        for (const auto& participant : model->state().participants)
            peers.push_back(participant.id);
        return peers;
    }

    std::vector<CallPeer> seen() {
        std::vector<CallPeer> peers;
        auto state = model->state();
        if (auto found = state.seen.find(group); found != state.seen.end())
            for (const auto& participant : found->second) peers.push_back(participant.id);
        return peers;
    }

    // The engine's name for a new link to another device, connected.
    std::string connect(const CallPeer& peer) {
        receive(CallSignal::join(), peer);
        const std::string link = engineLink(peer).value_or("");
        engine->report(CallLinkState::connected, link);
        return link;
    }

    // Whether each participant is shown as connecting again.
    std::vector<bool> again() {
        std::vector<bool> shown;
        for (const auto& participant : model->state().participants)
            shown.push_back(participant.isConnectingAgain);
        return shown;
    }

    // Whether each participant is shown as speaking.
    std::vector<bool> speaking() {
        std::vector<bool> shown;
        for (const auto& participant : model->state().participants)
            shown.push_back(participant.isSpeaking);
        return shown;
    }

    // Whether each participant is shown as muted.
    std::vector<bool> muted() {
        std::vector<bool> shown;
        for (const auto& participant : model->state().participants)
            shown.push_back(participant.isMuted);
        return shown;
    }

    // Lets the room look a few times at who is speaking, before a test claims nothing changed.
    void look() {
        const int before = engine->looks();
        EXPECT_TRUE(eventually([&] { return engine->looks() >= before + 40; }));
    }

    // Lets everything already delivered be handled, before a test claims nothing happened.
    static void settle() { std::this_thread::sleep_for(40ms); }

    const Timestamp now = 1'800'000'000;
    std::shared_ptr<test::FakeChatService> service = std::make_shared<test::FakeChatService>();
    std::shared_ptr<test::FakeCallEngine> engine = std::make_shared<test::FakeCallEngine>();
    std::shared_ptr<test::FakeUptime> uptime = std::make_shared<test::FakeUptime>();
    // The room's time of day, which stands still at now until a test moves it.
    std::shared_ptr<std::atomic<Timestamp>> clock = std::make_shared<std::atomic<Timestamp>>(now);
    std::unique_ptr<VoiceRoom> model;
    CallPeer me;

    static VoiceRoom::Timing timing(std::chrono::milliseconds connectTimeout,
                                    std::chrono::milliseconds pauseCheck) {
        VoiceRoom::Timing timing;
        timing.connectTimeout = connectTimeout;
        timing.pauseCheck = pauseCheck;
        timing.soundCheck = 2ms;
        timing.speechHolds = 8ms;
        timing.mutedAfter = 10ms;
        timing.hereGathers = 10ms;
        timing.recordCheck = 5ms;
        return timing;
    }

private:
    int nextEvent_ = 0;
};

using States = std::vector<std::optional<CallLinkState>>;

TEST(VoiceRoom, aDeviceInTheRoomOffersToTheOneThatJoins) {
    Room room;
    ASSERT_EQ(room.service->sentEvents().size(), 1u);
    EXPECT_EQ(room.service->sentEvents().front().kind, CallSignal::joinKind);
    EXPECT_EQ(room.engine->startCount(), 1);

    room.receive(CallSignal::join(), bob);
    auto offer = room.sent(CallSignal::offerKind);
    ASSERT_TRUE(offer);
    EXPECT_EQ(offer->signal.to, bob);
    EXPECT_EQ(offer->session, room.me.sessionId);
    ASSERT_EQ(room.engine->offered().size(), 1u);
    const std::string engineLink = room.engine->offered().front();
    EXPECT_EQ(offer->signal.sdp, "offer:" + engineLink);
    EXPECT_EQ(room.links(), States{CallLinkState::connecting});
    EXPECT_EQ(room.model->state().participants.front().name, std::optional<std::string>("Bob"));

    room.receive(CallSignal::answer(room.me, offer->signal.link, "bob's answer"), bob);
    EXPECT_TRUE(eventually([&] { return room.engine->accepted().size() == 1; }));
    EXPECT_EQ(room.engine->accepted().front(), std::make_pair(engineLink, std::string("bob's answer")));

    room.engine->report(CallLinkState::connected, engineLink);
    EXPECT_TRUE(eventually([&] { return room.links() == States{CallLinkState::connected}; }));
}

TEST(VoiceRoom, theDeviceThatJoinsAnswersAnOffer) {
    Room room;
    room.receive(CallSignal::offer(room.me, "00000000000000f1", "bob's offer"), bob);
    auto answer = room.sent(CallSignal::answerKind);
    ASSERT_TRUE(answer);
    ASSERT_EQ(room.engine->answered().size(), 1u);
    const auto [engineLink, offer] = room.engine->answered().front();
    EXPECT_EQ(answer->signal, CallSignal::answer(bob, "00000000000000f1", "answer:" + engineLink));
    EXPECT_EQ(offer, "bob's offer");
    EXPECT_TRUE(room.engine->offered().empty());

    // A relay may deliver the same event twice.
    room.receive(CallSignal::offer(room.me, "00000000000000f1", "bob's offer"), bob);
    Room::settle();
    EXPECT_EQ(room.engine->answered().size(), 1u);
}

TEST(VoiceRoom, whenBothOfferTheLowerDevicesOfferStands) {
    // Alice ranks below Bob: her offer stands and his is dropped.
    Room alice;
    alice.receive(CallSignal::join(), bob);
    auto offer = alice.sent(CallSignal::offerKind);
    ASSERT_TRUE(offer);
    alice.receive(CallSignal::offer(alice.me, "00000000000000f1", "bob's offer"), bob);
    Room::settle();
    EXPECT_TRUE(alice.engine->answered().empty());
    EXPECT_TRUE(alice.engine->closed().empty());
    alice.receive(CallSignal::answer(alice.me, offer->signal.link, "bob's answer"), bob);
    EXPECT_TRUE(eventually([&] { return alice.engine->accepted().size() == 1; }));

    // Carol ranks above Bob: she drops her own offer and answers his.
    Room carolRoom("carol");
    carolRoom.receive(CallSignal::join(), bob);
    auto own = carolRoom.sent(CallSignal::offerKind);
    ASSERT_TRUE(own);
    ASSERT_TRUE(eventually([&] { return carolRoom.engine->offered().size() == 1; }));
    const std::string dropped = carolRoom.engine->offered().front();
    carolRoom.receive(CallSignal::offer(carolRoom.me, "00000000000000f2", "bob's offer"), bob);
    auto answer = carolRoom.sent(CallSignal::answerKind);
    ASSERT_TRUE(answer);
    EXPECT_EQ(answer->signal.to, bob);
    EXPECT_EQ(answer->signal.link, "00000000000000f2");
    EXPECT_TRUE(eventually([&] { return carolRoom.engine->closed() == std::vector{dropped}; }));
    EXPECT_EQ(carolRoom.participants().size(), 1u);

    // Bob's answer to the offer Carol dropped changes nothing.
    carolRoom.receive(CallSignal::answer(carolRoom.me, own->signal.link, "late"), bob);
    Room::settle();
    EXPECT_TRUE(carolRoom.engine->accepted().empty());
}

TEST(VoiceRoom, anOlderOfferThatComesAfterTheAnswerReplacesNoLinkThatLives) {
    // Bob gave his offer up and answered Alice's, and the relay hands her the answer first.
    Room alice;
    alice.receive(CallSignal::join(), bob);
    const auto offer = alice.sent(CallSignal::offerKind);
    const auto link = alice.engineLink(bob);
    ASSERT_TRUE(offer);
    ASSERT_TRUE(link);
    alice.receive(CallSignal::answer(alice.me, offer->signal.link, "bob's answer"), bob);
    alice.receive(CallSignal::offer(alice.me, "00000000000000f1", "given up"), bob);
    alice.engine->report(CallLinkState::connected, *link);
    alice.receive(CallSignal::offer(alice.me, "00000000000000f2", "given up"), bob);
    Room::settle();
    EXPECT_TRUE(alice.engine->answered().empty());
    EXPECT_TRUE(alice.engine->closed().empty());
    EXPECT_EQ(alice.links(), States{CallLinkState::connected});

    // Once her link lost its packets, his offer is for a new one.
    alice.engine->report(CallLinkState::connecting, *link);
    alice.receive(CallSignal::offer(alice.me, "00000000000000f3", "again"), bob);
    EXPECT_TRUE(eventually([&] { return alice.engine->answered().size() == 1; }));
    EXPECT_TRUE(eventually([&] { return alice.engine->closed() == std::vector{*link}; }));
}

TEST(VoiceRoom, anOfferSentAfterTheAnswerReplacesALinkThatStillReadsAsConnected) {
    // Alice's computer slept, and Bob lost his end of the link meanwhile.
    Room alice;
    alice.receive(CallSignal::join(), bob);
    const auto offer = alice.sent(CallSignal::offerKind);
    const auto link = alice.engineLink(bob);
    ASSERT_TRUE(offer);
    ASSERT_TRUE(link);
    alice.receive(CallSignal::answer(alice.me, offer->signal.link, "bob's answer"), bob);
    alice.engine->report(CallLinkState::connected, *link);
    ASSERT_EQ(alice.links(), States{CallLinkState::connected});
    *alice.clock += 70;
    alice.receive(CallSignal::offer(alice.me, "00000000000000f1", "anew"), bob, alice.now + 70);
    ASSERT_TRUE(eventually([&] { return alice.engine->answered().size() == 1; }));
    EXPECT_EQ(alice.engine->answered().front().second, "anew");
    EXPECT_TRUE(eventually([&] { return alice.engine->closed() == std::vector{*link}; }));
}

TEST(VoiceRoom, staleEventsStartNothing) {
    Room room;
    room.receive(CallSignal::join(), bob, room.now - 2 * 3600);
    room.receive(CallSignal::join(), carol, room.now + 2 * 3600);
    // As far off as a time can be, either way.
    for (const Timestamp sentAt : {room.now + (Timestamp(1) << 63), ~Timestamp(0), Timestamp(0)})
        room.receive(CallSignal::join(), bob, sentAt);
    room.receive(CallSignal::offer(room.me, "00000000000000f1", "old"), bob, room.now - 61);
    Room::settle();
    EXPECT_TRUE(room.engine->offered().empty());
    EXPECT_TRUE(room.engine->answered().empty());
    EXPECT_TRUE(room.participants().empty());

    // A device that was offline hears hours later that a room was joined.
    Room outside("alice", false);
    outside.receive(CallSignal::join(), bob, outside.now - 2 * 3600);
    Room::settle();
    EXPECT_TRUE(outside.model->state().seen.empty());

    room.receive(CallSignal::join(), bob, room.now - 59);
    EXPECT_TRUE(eventually([&] { return room.engine->offered().size() == 1; }));
}

TEST(VoiceRoom, aDeviceThatLeavesIsDroppedAndItsLateJoinIgnored) {
    Room room;
    room.receive(CallSignal::join(), bob);
    ASSERT_TRUE(eventually([&] { return room.engine->offered().size() == 1; }));
    const std::string engineLink = room.engine->offered().front();

    room.receive(CallSignal::leave(), bob);
    EXPECT_TRUE(eventually([&] { return !room.engine->closed().empty(); }));
    // Twice when the engine was still at the link.
    for (const auto& closed : room.engine->closed()) EXPECT_EQ(closed, engineLink);
    EXPECT_TRUE(room.participants().empty());

    // Relays keep no order: the join may arrive after the leave.
    room.receive(CallSignal::join(), bob);
    Room::settle();
    EXPECT_EQ(room.engine->offered().size(), 1u);

    // The same account joining again does so as a new session.
    room.receive(CallSignal::join(), CallPeer{"bob", "00000000000000b1"});
    EXPECT_TRUE(eventually([&] { return room.engine->offered().size() == 2; }));
}

TEST(VoiceRoom, eventsFromOutsideTheGroupAreIgnored) {
    Room room;
    const CallPeer mallory{"mallory", "00000000000000e0"};
    room.receive(CallSignal::join(), mallory);
    room.receive(CallSignal::offer(room.me, "00000000000000f1", "mallory's offer"), mallory);
    Room::settle();
    EXPECT_TRUE(room.engine->offered().empty());
    EXPECT_TRUE(room.engine->answered().empty());
    EXPECT_TRUE(room.participants().empty());

    Room outside("alice", false);
    outside.receive(CallSignal::join(), mallory);
    Room::settle();
    EXPECT_TRUE(outside.model->state().seen.empty());
}

TEST(VoiceRoom, aMemberRemovedFromTheGroupLosesItsLink) {
    Room room;
    room.receive(CallSignal::join(), bob);
    room.receive(CallSignal::join(), carol);
    ASSERT_TRUE(eventually([&] { return room.engine->offered().size() == 2; }));
    EXPECT_EQ(room.participants(), (std::vector<CallPeer>{bob, carol}));

    room.service->setMembers({"alice", "carol"}, group);
    room.service->pushEvent(GroupEvent{"alice", group, GroupStateChanged{}});
    EXPECT_TRUE(eventually([&] { return room.participants() == std::vector<CallPeer>{carol}; }));
    // Twice when the engine was still at the link.
    EXPECT_TRUE(eventually([&] { return !room.engine->closed().empty(); }));

    // Removed itself, the device ends its call and sends nothing more to the group.
    room.service->setMembers({"carol"}, group);
    room.service->pushEvent(GroupEvent{"alice", group, GroupStateChanged{}});
    EXPECT_TRUE(eventually([&] { return !room.model->state().joinedGroupId; }));
    EXPECT_EQ(room.engine->stopCount(), 1);
    EXPECT_TRUE(room.sentContents(CallSignal::leaveKind).empty());
}

TEST(VoiceRoom, aDeviceTakenOutOfTheGroupEndsItsRoomWithoutAskingForTheMembers) {
    Room room;
    room.receive(CallSignal::join(), bob);
    ASSERT_TRUE(eventually([&] { return room.engine->offered().size() == 1; }));
    room.service->setFailure(Error(Error::Code::other, "no such group"));
    room.service->pushEvent(GroupEvent{"alice", "another group", GroupLeft{}});
    EXPECT_TRUE(room.model->state().joinedGroupId);
    EXPECT_EQ(room.engine->stopCount(), 0);

    room.service->pushEvent(GroupEvent{"alice", group, GroupLeft{}});
    EXPECT_FALSE(room.model->state().joinedGroupId);
    EXPECT_TRUE(room.participants().empty());
    EXPECT_TRUE(room.model->state().seen.empty());
    EXPECT_EQ(room.engine->stopCount(), 1);
    EXPECT_TRUE(room.sentContents(CallSignal::leaveKind).empty());
    room.service->pushEvent(GroupEvent{"alice", group, GroupLeft{}});
    EXPECT_EQ(room.engine->stopCount(), 1);
    EXPECT_FALSE(room.model->state().joinedGroupId);

    // Outside the room, it no longer shows who is in it either.
    Room outside("alice", false);
    outside.receive(CallSignal::join(), bob);
    EXPECT_TRUE(eventually([&] { return outside.model->state().seen.contains(group); }));
    outside.service->pushEvent(GroupEvent{"alice", group, GroupLeft{}});
    EXPECT_TRUE(outside.model->state().seen.empty());
    EXPECT_EQ(outside.engine->stopCount(), 0);
}

TEST(VoiceRoom, theLogSaysWhichWayAConnectedLinkGoes) {
    Room room;
    std::mutex mutex;
    std::vector<std::string> lines;
    room.model->setLog([&](const std::string& line) {
        std::lock_guard lock(mutex);
        lines.push_back(line);
    });
    room.receive(CallSignal::join(), bob);
    ASSERT_TRUE(eventually([&] { return room.engine->offered().size() == 1; }));
    room.engine->report(CallLinkState::connected, room.engine->offered().front());
    EXPECT_TRUE(eventually([&] {
        std::lock_guard lock(mutex);
        return std::find(lines.begin(), lines.end(), "link to bob goes turn") != lines.end();
    }));
    room.model->setLog({});
}

TEST(VoiceRoom, aMemberListThatCannotBeReadLeavesTheRoomAsItIs) {
    Room room;
    std::vector<std::string> lines;
    room.model->setLog([&](const std::string& line) { lines.push_back(line); });
    room.receive(CallSignal::join(), bob);
    ASSERT_TRUE(eventually([&] { return room.engine->offered().size() == 1; }));
    room.service->setMembers({"alice", "carol"}, group);
    room.service->setFailure(Error(Error::Code::other, "busy"));
    room.service->pushEvent(GroupEvent{"alice", group, GroupStateChanged{}});
    EXPECT_EQ(room.participants(), std::vector<CallPeer>{bob});
    EXPECT_EQ(room.engine->stopCount(), 0);
    // The offer's worker may still write to the log until it is taken away.
    room.model->setLog({});
    const std::string said = "the group changed and its members could not be read: busy";
    EXPECT_NE(std::find(lines.begin(), lines.end(), said), lines.end());

    // The next change that can be read is taken whole.
    room.service->setFailure(std::nullopt);
    room.service->pushEvent(GroupEvent{"alice", group, GroupStateChanged{}});
    EXPECT_TRUE(eventually([&] { return room.participants().empty(); }));
}

TEST(VoiceRoom, twoDevicesOfOneAccountLinkLikeAnyTwoDevices) {
    Room room;
    // Marmot handing the device its own join back starts nothing.
    room.receive(CallSignal::join(), room.me);
    Room::settle();
    EXPECT_TRUE(room.engine->offered().empty());

    const CallPeer phone{"alice", "00000000000000a9"};
    room.receive(CallSignal::join(), phone);
    auto offer = room.sent(CallSignal::offerKind);
    ASSERT_TRUE(offer);
    EXPECT_EQ(offer->signal.to, phone);
    ASSERT_EQ(room.model->state().participants.size(), 1u);
    EXPECT_TRUE(room.model->state().participants.front().isOwnAccount);

    // An offer for the phone is not this device's to answer.
    room.receive(CallSignal::offer(phone, "00000000000000f1", "for the phone"), bob);
    Room::settle();
    EXPECT_TRUE(room.engine->answered().empty());
}

TEST(VoiceRoom, anAnswerCountsOnlyFromTheDeviceThatWasOffered) {
    Room room;
    room.receive(CallSignal::join(), bob);
    auto offer = room.sent(CallSignal::offerKind);
    ASSERT_TRUE(offer);
    const std::string link = offer->signal.link;

    room.receive(CallSignal::answer(room.me, link, "carol's answer"), carol);
    room.receive(CallSignal::answer(room.me, link, "another session"),
                 CallPeer{"bob", "00000000000000b7"});
    Room::settle();
    EXPECT_TRUE(room.engine->accepted().empty());

    room.receive(CallSignal::answer(room.me, link, "bob's answer"), bob);
    EXPECT_TRUE(eventually([&] {
        const auto accepted = room.engine->accepted();
        return accepted.size() == 1 && accepted.front().second == "bob's answer";
    }));
}

TEST(VoiceRoom, anyFreshEventShowsItsSenderIsInTheRoom) {
    // Bob's join never arrived, his answer to Carol did.
    Room room;
    room.receive(CallSignal::answer(carol, "00000000000000f1", "for carol"), bob);
    auto offer = room.sent(CallSignal::offerKind);
    ASSERT_TRUE(offer);
    EXPECT_EQ(offer->signal.to, bob);
    EXPECT_TRUE(room.engine->accepted().empty());
}

TEST(VoiceRoom, aLinkThatDoesNotConnectInTimeFails) {
    Room room("alice", true, 30ms);
    room.receive(CallSignal::join(), bob);
    EXPECT_TRUE(eventually([&] { return room.links() == States{CallLinkState::failed}; }));
    EXPECT_TRUE(eventually([&] { return room.engine->closed().size() == 1; }));

    // Bob offering anew replaces the failed link.
    room.receive(CallSignal::offer(room.me, "00000000000000f1", "again"), bob);
    ASSERT_TRUE(eventually([&] { return room.engine->answered().size() == 1; }));
    const std::string engineLink = room.engine->answered().front().first;
    room.engine->report(CallLinkState::connected, engineLink);
    EXPECT_TRUE(eventually([&] { return room.links() == States{CallLinkState::connected}; }));
    std::this_thread::sleep_for(60ms);
    EXPECT_EQ(room.links(), States{CallLinkState::connected});
}

TEST(VoiceRoom, aLinkThatFailedIsClosedAndStaysFailed) {
    Room room;
    room.receive(CallSignal::join(), bob);
    const auto engineLink = room.engineLink(bob);
    ASSERT_TRUE(engineLink);
    room.engine->report(CallLinkState::connected, *engineLink);
    EXPECT_EQ(room.links(), States{CallLinkState::connected});
    room.engine->report(CallLinkState::failed, *engineLink);
    EXPECT_EQ(room.links(), States{CallLinkState::failed});
    EXPECT_TRUE(eventually([&] { return room.engine->closed() == std::vector{*engineLink}; }));

    // What WebRTC said before it was closed may come after.
    room.engine->report(CallLinkState::connected, *engineLink);
    room.engine->report(CallLinkState::failed, *engineLink);
    Room::settle();
    EXPECT_EQ(room.links(), States{CallLinkState::failed});
    EXPECT_EQ(room.engine->closed(), std::vector{*engineLink});
}

TEST(VoiceRoom, outsideTheRoomADeviceSeesWhoJoinsAndLeaves) {
    Room room("alice", false);
    room.receive(CallSignal::join(), bob);
    EXPECT_TRUE(eventually([&] { return room.seen() == std::vector<CallPeer>{bob}; }));
    const auto seen = room.model->state().seen.at(group).front();
    EXPECT_EQ(seen.name, std::optional<std::string>("Bob"));
    EXPECT_FALSE(seen.link.has_value());
    EXPECT_TRUE(room.engine->offered().empty());
    EXPECT_TRUE(room.service->sentEvents().empty());

    room.receive(CallSignal::leave(), bob);
    EXPECT_TRUE(eventually([&] { return room.model->state().seen.empty(); }));
}

TEST(VoiceRoom, leavingSaysSoAndReleasesTheEngine) {
    Room room;
    room.receive(CallSignal::join(), bob);
    ASSERT_TRUE(eventually([&] { return room.engine->offered().size() == 1; }));
    room.engine->report(CallLinkState::connected, room.engine->offered().front());
    EXPECT_TRUE(eventually([&] { return room.links() == States{CallLinkState::connected}; }));

    room.model->choices()->setMuted(true);
    EXPECT_TRUE(room.model->state().isMuted);
    EXPECT_TRUE(eventually([&] { return room.engine->isMuted(); }));

    room.model->leave();
    EXPECT_FALSE(room.model->state().joinedGroupId);
    EXPECT_TRUE(room.participants().empty());
    EXPECT_EQ(room.engine->stopCount(), 1);
    auto leave = room.sent(CallSignal::leaveKind);
    ASSERT_TRUE(leave);
    EXPECT_EQ(leave->session, room.me.sessionId);
    // Whoever was connected is still in the room after this device left it.
    EXPECT_EQ(room.seen(), std::vector<CallPeer>{bob});

    // Joining again is a new session.
    room.model->join(group);
    const auto joins = room.sentContents(CallSignal::joinKind);
    ASSERT_EQ(joins.size(), 2u);
    EXPECT_NE(joins.front(), joins.back());
}

TEST(VoiceRoom, withoutTheMicrophoneNobodyJoins) {
    Room room("alice", false);
    room.engine->setStartFailure(Error(Error::Code::microphoneUnavailable, "no device"));
    try {
        room.model->join(group);
        FAIL() << "joined without a microphone";
    } catch (const Error& error) {
        EXPECT_EQ(error.code(), Error::Code::microphoneUnavailable);
    }
    EXPECT_FALSE(room.model->state().joinedGroupId);
    EXPECT_FALSE(room.model->state().isJoining);
    EXPECT_TRUE(room.service->sentEvents().empty());
}

TEST(VoiceRoom, aJoinThatCannotBeSentLeavesTheRoom) {
    Room room("alice", false);
    room.service->setSendFailure(Error(Error::Code::other, "offline"));
    EXPECT_THROW(room.model->join(group), Error);
    EXPECT_FALSE(room.model->state().joinedGroupId);
    EXPECT_FALSE(room.model->state().isJoining);
    EXPECT_EQ(room.engine->startCount(), 1);
    EXPECT_EQ(room.engine->stopCount(), 1);
}

TEST(VoiceRoom, everyChangeReachesTheRoomsReaders) {
    Room room("alice", false);
    std::mutex mutex;
    std::vector<VoiceRoom::State> states;
    auto changes = room.model->changes([&](const VoiceRoom::State& state) {
        std::lock_guard lock(mutex);
        states.push_back(state);
    });
    room.model->join(group);
    std::lock_guard lock(mutex);
    ASSERT_GE(states.size(), 2u);
    EXPECT_TRUE(states.front().isJoining);
    EXPECT_EQ(states.back().joinedGroupId, std::optional<std::string>(group));
    EXPECT_FALSE(states.back().isJoining);
}

TEST(VoiceRoom, aDeviceSharesItsScreenUntilItStopsOrLeaves) {
    Room room;
    EXPECT_TRUE(room.model->canShareScreen());
    room.model->startScreenShare();
    EXPECT_TRUE(room.model->state().isSharingScreen);
    EXPECT_TRUE(room.engine->isSharing());

    room.model->stopScreenShare();
    EXPECT_FALSE(room.model->state().isSharingScreen);
    EXPECT_EQ(room.engine->shareStopCount(), 1);
    room.model->stopScreenShare();
    EXPECT_EQ(room.engine->shareStopCount(), 1);

    // Leaving ends the share with the call.
    room.model->startScreenShare();
    EXPECT_TRUE(room.model->state().isSharingScreen);
    room.model->leave();
    EXPECT_FALSE(room.model->state().isSharingScreen);
    EXPECT_FALSE(room.engine->isSharing());
}

TEST(VoiceRoom, nothingIsSharedOutsideARoomOrFromADeviceThatCannot) {
    Room outside("alice", false);
    outside.model->startScreenShare();
    EXPECT_FALSE(outside.model->state().isSharingScreen);
    EXPECT_EQ(outside.engine->shareStartCount(), 0);

    Room room;
    room.engine->setCanShareScreen(false);
    EXPECT_FALSE(room.model->canShareScreen());
    room.model->startScreenShare();
    EXPECT_FALSE(room.model->state().isSharingScreen);
    EXPECT_EQ(room.engine->shareStartCount(), 0);
}

// Where the Mac's picker closes quietly, the person learns here that nothing was shared.
TEST(VoiceRoom, pickingNothingSharesNothingAndSaysSo) {
    Room room;
    for (auto code : {Error::Code::screenNotPicked, Error::Code::screenUnavailable}) {
        room.engine->setShareFailure(Error(code, "test"));
        try {
            room.model->startScreenShare();
            ADD_FAILURE() << "a share started that the engine refused";
        } catch (const Error& error) {
            EXPECT_EQ(error.code(), code);
        }
        EXPECT_FALSE(room.model->state().isSharingScreen);
    }
    room.model->startScreenShare();
    EXPECT_TRUE(room.model->state().isSharingScreen);
}

TEST(VoiceRoom, aShareThatEndsByItselfIsOver) {
    Room room;
    room.model->startScreenShare();
    room.engine->endShare();
    EXPECT_TRUE(eventually([&] { return !room.model->state().isSharingScreen; }));
    EXPECT_EQ(room.engine->shareStopCount(), 0);

    room.model->startScreenShare();
    EXPECT_TRUE(room.model->state().isSharingScreen);
}

TEST(VoiceRoom, noScreenOpensByItself) {
    Room room;
    const auto toBob = room.connect(bob);
    const auto toCarol = room.connect(carol);
    const auto sharing = [&] {
        std::vector<bool> all;
        for (const auto& participant : room.model->state().participants)
            all.push_back(participant.isSharingScreen);
        return all;
    };
    EXPECT_EQ(sharing(), (std::vector{false, false}));

    room.engine->reportScreen(true, toCarol);
    EXPECT_EQ(sharing(), (std::vector{false, true}));
    EXPECT_FALSE(room.model->state().watchedScreen);
    EXPECT_FALSE(room.model->state().isWatchedScreenOn);

    // A screen of a link the room does not have changes nothing.
    room.engine->reportScreen(true, "no such link");
    EXPECT_EQ(sharing(), (std::vector{false, true}));
}

// Who is marked as watched, in the list's order.
std::vector<CallPeer> watched(const Room& room) {
    std::vector<CallPeer> all;
    for (const auto& participant : room.model->state().participants)
        if (participant.isWatched) all.push_back(participant.id);
    return all;
}

TEST(VoiceRoom, aPersonWatchesOneScreenUntilTheyStop) {
    Room room;
    const auto toBob = room.connect(bob);
    const auto toCarol = room.connect(carol);
    const auto shown = [&] { return room.model->state().watchedScreen; };
    // A device that shares nothing cannot be watched, not even ahead of its share.
    room.engine->reportScreen(true, toBob);
    room.model->watchScreen(carol);
    room.engine->reportScreen(true, toCarol);
    EXPECT_FALSE(shown());

    room.model->watchScreen(carol);
    EXPECT_EQ(shown(), carol);
    EXPECT_TRUE(room.model->state().isWatchedScreenOn);
    EXPECT_EQ(watched(room), std::vector<CallPeer>{carol});
    // What another device shares changes nothing, nor does asking for a screen it does not share.
    room.engine->reportScreen(false, toBob);
    room.model->watchScreen(bob);
    EXPECT_EQ(shown(), carol);
    room.engine->reportScreen(true, toBob);
    EXPECT_EQ(shown(), carol);

    room.model->watchScreen(bob);
    EXPECT_EQ(shown(), bob);
    EXPECT_EQ(watched(room), std::vector<CallPeer>{bob});
    room.model->stopWatching();
    EXPECT_FALSE(shown());
    EXPECT_FALSE(room.model->state().isWatchedScreenOn);
    EXPECT_EQ(watched(room), std::vector<CallPeer>{});

    room.model->watchScreen(bob);
    room.model->leave();
    EXPECT_FALSE(shown());
}

TEST(VoiceRoom, aWatchedScreenGoesAwayWithItsShareAndNoOtherOpens) {
    VoiceRoom::Timing timing = Room::timing(30s, 5s);
    timing.watchHolds = 30ms;
    Room room("alice", true, timing);
    const auto toBob = room.connect(bob);
    const auto toCarol = room.connect(carol);
    room.engine->reportScreen(true, toBob);
    room.engine->reportScreen(true, toCarol);
    room.model->watchScreen(carol);
    room.engine->reportScreen(false, toCarol);
    EXPECT_FALSE(room.model->state().isWatchedScreenOn);
    EXPECT_TRUE(eventually([&] { return !room.model->state().watchedScreen; }));
    // A share the same device starts later has to be watched anew.
    room.engine->reportScreen(true, toCarol);
    EXPECT_FALSE(room.model->state().watchedScreen);

    // At once with a device that leaves.
    room.model->watchScreen(bob);
    room.receive(CallSignal::leave(), bob);
    EXPECT_FALSE(room.model->state().watchedScreen);
}

TEST(VoiceRoom, picturesThatStopForAMomentLeaveTheScreenWatched) {
    VoiceRoom::Timing timing = Room::timing(30s, 5s);
    timing.watchHolds = 150ms;
    Room room("alice", true, timing);
    const auto toBob = room.connect(bob);
    room.engine->reportScreen(true, toBob);
    room.model->watchScreen(bob);
    room.engine->reportScreen(false, toBob);
    EXPECT_EQ(room.model->state().watchedScreen, bob);
    EXPECT_EQ(watched(room), std::vector<CallPeer>{bob});
    room.engine->reportScreen(true, toBob);
    EXPECT_TRUE(room.model->state().isWatchedScreenOn);
    // Past the first wait, whose end is nothing to a share that goes on.
    std::this_thread::sleep_for(200ms);
    EXPECT_EQ(room.model->state().watchedScreen, bob);
    // Each stop gets the whole time, and nothing of an earlier one ends it.
    room.engine->reportScreen(false, toBob);
    std::this_thread::sleep_for(75ms);
    room.engine->reportScreen(true, toBob);
    room.engine->reportScreen(false, toBob);
    std::this_thread::sleep_for(100ms);
    EXPECT_EQ(room.model->state().watchedScreen, bob);
    EXPECT_TRUE(eventually([&] { return !room.model->state().watchedScreen; }));
}

TEST(VoiceRoom, aScreenIsWatchedOnOnceItsDeviceIsBack) {
    VoiceRoom::Timing timing = Room::timing(30s, 5ms);
    timing.watchHolds = 60ms;
    Room room("alice", true, timing);
    const auto toBob = room.connect(bob);
    room.engine->reportScreen(true, toBob);
    room.model->watchScreen(bob);
    room.engine->report(CallLinkState::failed, toBob);
    EXPECT_FALSE(room.model->state().isWatchedScreenOn);
    // However long it takes to come back.
    std::this_thread::sleep_for(120ms);
    EXPECT_EQ(room.model->state().watchedScreen, bob);
    const auto comeBack = [&] {
        const std::size_t before = room.engine->offered().size();
        room.receive(CallSignal::join(), bob);
        EXPECT_TRUE(eventually([&] { return room.engine->offered().size() == before + 1; }));
        return room.engine->offered().back();
    };
    const auto again = comeBack();
    room.engine->report(CallLinkState::connected, again);
    // Its pictures come a moment after its sound.
    EXPECT_EQ(room.model->state().watchedScreen, bob);
    room.engine->reportScreen(true, again);
    EXPECT_TRUE(room.model->state().isWatchedScreenOn);
    EXPECT_EQ(room.model->state().watchedScreen, bob);

    // One that comes back and shares no more is not waited for.
    room.engine->report(CallLinkState::failed, again);
    room.engine->report(CallLinkState::connected, comeBack());
    EXPECT_TRUE(eventually([&] { return !room.model->state().watchedScreen; }));
}

TEST(VoiceRoom, theShareSettingsReachTheEngineAndOutliveTheRoom) {
    using Quality = ShareSettings::Quality;
    const ShareSettings lighter{Quality::lighter, ShareSettings::Priority::sharpness};
    Room room;
    EXPECT_EQ(room.model->state().shareSettings, ShareSettings());
    EXPECT_EQ(room.model->state().shareSettings.priority, ShareSettings::Priority::movement);
    room.model->setShareSettings(lighter);
    EXPECT_EQ(room.model->state().shareSettings, lighter);
    EXPECT_TRUE(eventually([&] { return room.engine->shareSettings() == lighter; }));

    room.model->leave();
    EXPECT_EQ(room.model->state().shareSettings, lighter);

    // The engine ends with the last of many picks, whichever thread was the slowest.
    for (int i = 0; i < 40; ++i)
        room.model->setShareSettings({i % 2 ? Quality::higher : Quality::lighter});
    room.model->setShareSettings({Quality::normal});
    room.model.reset();
    EXPECT_EQ(room.engine->shareSettings(), ShareSettings{Quality::normal});
}

TEST(VoiceRoom, aLinkThatNeverConnectedEndsTheWatching) {
    Room room("alice", true, 300ms);
    room.receive(CallSignal::join(), bob);
    const auto toBob = room.engineLink(bob);
    ASSERT_TRUE(toBob);
    room.engine->reportScreen(true, *toBob);
    room.model->watchScreen(bob);
    EXPECT_EQ(room.model->state().watchedScreen, bob);
    EXPECT_TRUE(eventually([&] { return room.links() == States{CallLinkState::failed}; }));
    EXPECT_FALSE(room.model->state().watchedScreen);
    EXPECT_FALSE(room.model->state().participants.front().isSharingScreen);
}

TEST(VoiceRoom, aViewGetsThePicturesOfADevicesScreen) {
    Room room;
    room.receive(CallSignal::join(), bob);
    const auto toBob = room.engineLink(bob);
    ASSERT_TRUE(toBob);

    std::mutex mutex;
    std::vector<ScreenFrame> pictures;
    auto reading = room.model->screenFrames(bob, [&](const ScreenFrame& frame) {
        std::lock_guard lock(mutex);
        pictures.push_back(frame);
    });
    room.engine->sendPicture({32, 16, std::make_shared<std::vector<std::uint8_t>>(32 * 16 * 4)},
                             *toBob);
    {
        std::lock_guard lock(mutex);
        ASSERT_EQ(pictures.size(), 1u);
        EXPECT_EQ(pictures.front().width, 32);
        EXPECT_EQ(pictures.front().height, 16);
    }
    reading.reset();
    EXPECT_EQ(room.engine->pictureReaders(*toBob), 0);

    // A device this one has no link to has no pictures.
    bool any = false;
    auto none = room.model->screenFrames(carol, [&](const ScreenFrame&) { any = true; });
    Room::settle();
    EXPECT_FALSE(any);
}

TEST(VoiceRoom, theGroupAskedForLastIsTheOneJoined) {
    Room room("alice", false);
    room.service->setMembers({"alice", "bob"}, "other");
    test::Gate opening;
    opening.shut();
    room.engine->onStart([&] { opening.pass(); });
    std::thread first([&] { room.model->join(group); });
    ASSERT_TRUE(eventually([&] { return opening.holdsOne(); }));
    std::thread second(room.model->joining("other"));
    std::this_thread::sleep_for(40ms);
    // The engine stops before it starts for the next room.
    EXPECT_EQ(room.engine->startCount(), 0);
    opening.open();
    first.join();
    second.join();
    EXPECT_EQ(room.model->state().joinedGroupId, "other");
    EXPECT_FALSE(room.model->state().isJoining);
    EXPECT_EQ(room.engine->startCount(), room.engine->stopCount() + 1);
    // Nothing went to the group it never entered.
    for (const auto& event : room.service->sentEvents()) EXPECT_EQ(event.groupId, "other");
}

TEST(VoiceRoom, anotherRoomOpensAfterOneThatEndedByItself) {
    Room room;
    room.service->setMembers({"alice", "bob"}, "other");
    // Removed from the group.
    room.service->setMembers({"bob", "carol"}, group);
    room.service->pushEvent(GroupEvent{"alice", group, GroupStateChanged{}});
    EXPECT_FALSE(room.model->state().joinedGroupId);
    room.model->join("other");
    EXPECT_EQ(room.model->state().joinedGroupId, "other");
    room.model->leave();
    // No sound device.
    room.engine->setStartFailure(Error(Error::Code::microphoneUnavailable, "no microphone"));
    EXPECT_THROW(room.model->join("other"), Error);
    room.engine->setStartFailure(std::nullopt);
    room.model->join("other");
    EXPECT_EQ(room.model->state().joinedGroupId, "other");
    // The join could not be sent.
    room.model->leave();
    room.service->setSendFailure(Error(Error::Code::other, "offline"));
    EXPECT_THROW(room.model->join("other"), Error);
    room.service->setSendFailure(std::nullopt);
    room.model->join("other");
    EXPECT_EQ(room.model->state().joinedGroupId, "other");
}

TEST(VoiceRoom, ofTwoQuickMutesTheEngineKeepsTheNewer) {
    // An engine that is busy most of the time holds calls up, which lets one overtake another.
    Room room;
    room.engine->offer(std::string(20000, 'x'));
    std::atomic<bool> isDone = false;
    std::thread busy([&] {
        while (!isDone) room.engine->offered();
    });
    int apart = 0;
    const auto choices = room.model->choices();
    for (int i = 0; i < 100; ++i) {
        std::vector<std::thread> callers;
        for (const bool isMuted : {true, false})
            callers.emplace_back([&] { choices->setMuted(isMuted); });
        for (auto& caller : callers) caller.join();
        if (!eventually([&] { return room.engine->isMuted() == choices->state().isMuted; }))
            ++apart;
    }
    isDone = true;
    busy.join();
    EXPECT_EQ(apart, 0);
}

TEST(VoiceRoom, aDeviceThatWasPausedSaysItsJoinAgain) {
    Room room("alice", true, 30s, 5ms);
    // As long as an event stays fresh is no pause.
    room.uptime->pass(60s);
    Room::settle();
    EXPECT_EQ(room.joins().size(), 1u);

    room.uptime->pass(61s);
    EXPECT_TRUE(eventually([&] { return room.joins().size() == 2; }));
    Room::settle();
    EXPECT_EQ(room.joins(), (std::vector{room.me.sessionId, room.me.sessionId}));
    EXPECT_EQ(room.model->state().joinedGroupId, std::optional<std::string>(group));
    EXPECT_TRUE(room.sentContents(CallSignal::leaveKind).empty());

    // Out of the room nothing is said.
    room.model->leave();
    room.uptime->passed += 61'000;
    Room::settle();
    EXPECT_EQ(room.joins().size(), 2u);
}

TEST(VoiceRoom, aPausedDeviceSaysNothingWhileEveryLinkLives) {
    Room room("alice", true, 30s, 5ms);
    room.receive(CallSignal::join(), bob);
    room.receive(CallSignal::join(), carol);
    const auto toBob = room.engineLink(bob);
    const auto toCarol = room.engineLink(carol);
    ASSERT_TRUE(toBob && toCarol);
    // One that is being opened lives too.
    room.engine->report(CallLinkState::connected, *toBob);
    room.uptime->pass(61s);
    Room::settle();
    EXPECT_EQ(room.joins().size(), 1u);
    room.engine->report(CallLinkState::connected, *toCarol);

    // WebRTC notices after a while that a link died, and the first to go counts.
    room.engine->report(CallLinkState::connecting, *toCarol);
    EXPECT_TRUE(eventually([&] { return room.joins().size() == 2; }));
    room.engine->report(CallLinkState::failed, *toBob);
    Room::settle();
    EXPECT_EQ(room.joins().size(), 2u);
}

TEST(VoiceRoom, aLinkThatOnlyLostItsPacketsIsNoReasonToJoinAgain) {
    Room room("alice", true, 30s, 5ms);
    const auto link = room.connect(bob);
    for (const auto time : {61s, 31s, 31s}) room.uptime->pass(time);
    EXPECT_EQ(room.again(), std::vector{false});
    room.engine->report(CallLinkState::connecting, link);
    EXPECT_EQ(room.again(), std::vector{true});
    room.uptime->pass(50s);
    Room::settle();
    EXPECT_EQ(room.joins().size(), 1u);
    room.engine->report(CallLinkState::connected, link);
    EXPECT_EQ(room.again(), std::vector{false});
}

TEST(VoiceRoom, aJoinAfterAPauseIsTriedUntilItIsSent) {
    Room room("alice", true, 30s, 5ms);
    room.service->setFailure(Error(Error::Code::other, "offline"));
    room.uptime->pass(61s);
    Room::settle();
    EXPECT_EQ(room.joins().size(), 1u);
    EXPECT_TRUE(room.model->state().joinedGroupId);
    room.service->setFailure(std::nullopt);
    EXPECT_TRUE(eventually([&] { return room.joins().size() == 2; }));

    // After as long as an event stays fresh it gives up.
    room.service->setFailure(Error(Error::Code::other, "offline"));
    for (const auto time : {61s, 31s, 31s}) room.uptime->pass(time);
    room.service->setFailure(std::nullopt);
    Room::settle();
    EXPECT_EQ(room.joins().size(), 2u);
}

TEST(VoiceRoom, aSecondJoinReplacesOnlyADeadLink) {
    Room room;
    room.receive(CallSignal::join(), bob);
    const auto link = room.engineLink(bob);
    ASSERT_TRUE(link);
    room.receive(CallSignal::join(), bob);
    room.engine->report(CallLinkState::connected, *link);
    room.receive(CallSignal::join(), bob);
    Room::settle();
    EXPECT_EQ(room.engine->offered(), std::vector{*link});

    room.engine->report(CallLinkState::failed, *link);
    // Another event of the device does not reopen it, nor does a join that is too old.
    room.receive(CallSignal::answer(carol, "00000000000000f1", "for carol"), bob);
    room.receive(CallSignal::join(), bob, room.now - 61);
    Room::settle();
    EXPECT_EQ(room.engine->offered().size(), 1u);
    room.receive(CallSignal::join(), bob);
    EXPECT_TRUE(eventually([&] { return room.engine->offered().size() == 2; }));
    EXPECT_EQ(room.links(), States{CallLinkState::connecting});

    // Nor does one that lost its packets count, before WebRTC gives it up.
    const std::string second = room.engine->offered().back();
    room.engine->report(CallLinkState::connected, second);
    room.engine->report(CallLinkState::connecting, second);
    room.receive(CallSignal::join(), bob);
    EXPECT_TRUE(eventually([&] { return room.engine->offered().size() == 3; }));
    EXPECT_TRUE(eventually([&] {
        const auto closed = room.engine->closed();
        return std::find(closed.begin(), closed.end(), second) != closed.end();
    }));
}

TEST(VoiceRoom, aLinkThatWasConnectedAndFailsComesBackByItself) {
    Room room("alice", true, 30s, 5ms);
    room.receive(CallSignal::join(), bob);
    const auto link = room.engineLink(bob);
    ASSERT_TRUE(link);
    EXPECT_EQ(room.again(), std::vector{false});
    room.engine->report(CallLinkState::connected, *link);
    room.engine->report(CallLinkState::failed, *link);
    EXPECT_EQ(room.links(), States{CallLinkState::failed});
    EXPECT_EQ(room.again(), std::vector{true});
    Room::settle();
    EXPECT_EQ(room.joins().size(), 1u);
    room.uptime->pass(1s);
    EXPECT_TRUE(eventually([&] { return room.joins().size() == 2; }));
    EXPECT_EQ(room.joins(), (std::vector{room.me.sessionId, room.me.sessionId}));

    // Bob offers anew, as every app does at a second join when its own end is dead.
    room.receive(CallSignal::offer(room.me, "00000000000000f1", "again"), bob);
    ASSERT_TRUE(eventually([&] { return room.engine->answered().size() == 1; }));
    EXPECT_EQ(room.links(), States{CallLinkState::connecting});
    EXPECT_EQ(room.again(), std::vector{true});
    room.engine->report(CallLinkState::connected, room.engine->answered().front().first);
    EXPECT_EQ(room.links(), States{CallLinkState::connected});
    EXPECT_EQ(room.again(), std::vector{false});
    for (int i = 0; i < 6; ++i) room.uptime->pass(50s);
    Room::settle();
    EXPECT_EQ(room.joins().size(), 2u);
}

TEST(VoiceRoom, theJoinForALostLinkWaitsForNoLook) {
    VoiceRoom::Timing timing;
    timing.joinAgainAfter.front() = 20ms;
    timing.pauseCheck = 10min;
    Room room("alice", true, timing);
    room.engine->report(CallLinkState::failed, room.connect(bob));
    room.uptime->passed += 20;
    EXPECT_TRUE(eventually([&] { return room.joins().size() == 2; }));
}

TEST(VoiceRoom, linksThatFailTogetherCostOneJoin) {
    Room room("alice", true, 30s, 5ms);
    const auto toBob = room.connect(bob);
    const auto toCarol = room.connect(carol);
    room.engine->report(CallLinkState::failed, toBob);
    room.uptime->passed += 500;
    room.engine->report(CallLinkState::failed, toCarol);
    room.uptime->passed += 500;
    EXPECT_TRUE(eventually([&] { return room.joins().size() == 2; }));
    room.uptime->pass(9s);
    Room::settle();
    EXPECT_EQ(room.joins().size(), 2u);
}

TEST(VoiceRoom, aDeviceThatNeverAnswersEndsTheJoins) {
    Room room("alice", true, 30s, 5ms);
    room.engine->report(CallLinkState::failed, room.connect(bob));
    std::size_t said = 1;
    const auto isSaidAfter = [&](std::vector<std::chrono::seconds> times) {
        for (const auto time : times) {
            Room::settle();
            EXPECT_EQ(room.joins().size(), said);
            EXPECT_EQ(room.again(), std::vector{true});
            room.uptime->pass(time);
        }
        ++said;
        EXPECT_TRUE(eventually([&] { return room.joins().size() == said; }));
    };
    isSaidAfter({1s});
    isSaidAfter({9s, 1s});
    isSaidAfter({29s, 1s});
    isSaidAfter({59s, 30s, 1s});
    room.uptime->pass(29s);
    Room::settle();
    EXPECT_EQ(room.again(), std::vector{true});
    room.uptime->pass(1s);
    EXPECT_TRUE(eventually([&] { return room.again() == std::vector{false}; }));
    EXPECT_EQ(room.links(), States{CallLinkState::failed});
    for (int i = 0; i < 20; ++i) room.uptime->pass(50s);
    Room::settle();
    EXPECT_EQ(room.joins().size(), 5u);

    // Its own join still brings the link back.
    room.receive(CallSignal::join(), bob);
    EXPECT_TRUE(eventually([&] { return room.engine->offered().size() == 2; }));
}

TEST(VoiceRoom, aLinkThatComesBackAndNeverConnectsEndsTheJoinsToo) {
    Room room("alice", true, 30ms, 5ms);
    room.engine->report(CallLinkState::failed, room.connect(bob));
    for (int i = 1; i <= 8; ++i) {
        for (const auto time : {50s, 50s}) room.uptime->pass(time);
        room.receive(CallSignal::offer(room.me, hex(0xf0 + i), "again"), bob);
        ASSERT_TRUE(eventually([&] { return room.engine->answered().size() == std::size_t(i); }));
        ASSERT_TRUE(eventually([&] { return room.links() == States{CallLinkState::failed}; }));
    }
    for (const auto time : {50s, 50s}) room.uptime->pass(time);
    Room::settle();
    EXPECT_EQ(room.joins().size(), 5u);
    EXPECT_EQ(room.again(), std::vector{false});
}

TEST(VoiceRoom, onlyALinkThatHeldHasAllItsJoinsAgain) {
    Room room("alice", true, 30s, 5ms);
    std::string link = room.connect(bob);
    const auto joinsUntilGivenUp = [&] {
        const std::size_t before = room.joins().size();
        room.engine->report(CallLinkState::failed, link);
        for (int i = 0; i < 6; ++i) room.uptime->pass(50s);
        EXPECT_TRUE(eventually([&] { return room.again() == std::vector{false}; }));
        return room.joins().size() - before;
    };
    const auto comesBack = [&](int offer) {
        room.receive(CallSignal::offer(room.me, hex(0xf0 + offer), "again"), bob);
        ASSERT_TRUE(
            eventually([&] { return room.engine->answered().size() == std::size_t(offer); }));
        link = room.engine->answered().back().first;
        room.engine->report(CallLinkState::connected, link);
    };
    EXPECT_EQ(joinsUntilGivenUp(), 4u);
    comesBack(1);
    room.uptime->pass(59s);
    EXPECT_EQ(joinsUntilGivenUp(), 0u);
    comesBack(2);
    for (const auto time : {30s, 30s}) room.uptime->pass(time);
    EXPECT_EQ(joinsUntilGivenUp(), 4u);
}

TEST(VoiceRoom, aLinkThatNeverConnectedCallsForNoJoin) {
    Room room("alice", true, 30ms, 5ms);
    room.receive(CallSignal::join(), bob);
    EXPECT_TRUE(eventually([&] { return room.links() == States{CallLinkState::failed}; }));
    EXPECT_EQ(room.again(), std::vector{false});
    for (const auto time : {1s, 50s, 50s}) room.uptime->pass(time);
    Room::settle();
    EXPECT_EQ(room.joins().size(), 1u);
}

TEST(VoiceRoom, withoutARelayTheJoinWaitsUntilOneIsBack) {
    Room room("alice", true, 30s, 5ms);
    room.service->setIsConnected(false);
    room.engine->report(CallLinkState::failed, room.connect(bob));
    for (int i = 0; i < 8; ++i) room.uptime->pass(50s);
    Room::settle();
    EXPECT_EQ(room.joins().size(), 1u);
    EXPECT_EQ(room.again(), std::vector{true});
    room.service->setIsConnected(true);
    EXPECT_TRUE(eventually([&] { return room.joins().size() == 2; }));
    for (int i = 0; i < 8; ++i) room.uptime->pass(50s);
    EXPECT_TRUE(eventually([&] { return room.again() == std::vector{false}; }));
    EXPECT_EQ(room.joins().size(), 5u);

    // The joins may have gone nowhere before Marmot noticed that the relays were gone.
    room.service->setIsConnected(false);
    EXPECT_TRUE(eventually([&] { return room.again() == std::vector{true}; }));
    EXPECT_EQ(room.joins().size(), 5u);
    room.service->setIsConnected(true);
    EXPECT_TRUE(eventually([&] { return room.joins().size() == 6; }));
}

TEST(VoiceRoom, nobodyIsCalledAgainAfterALeave) {
    const auto removed = [](Room& room) {
        room.service->setMembers({"alice", "carol"}, group);
        room.service->pushEvent(GroupEvent{"alice", group, GroupStateChanged{}});
    };
    const auto left = [](Room& room) { room.receive(CallSignal::leave(), bob); };
    const auto leaves = [](Room& room) { room.model->leave(); };
    for (const auto& ends : std::vector<std::function<void(Room&)>>{removed, left, leaves}) {
        Room room("alice", true, 30s, 5ms);
        room.engine->report(CallLinkState::failed, room.connect(bob));
        ends(room);
        EXPECT_TRUE(eventually([&] { return room.participants().empty(); }));
        room.uptime->passed += 50'000;
        Room::settle();
        EXPECT_EQ(room.joins().size(), 1u);
    }
}

const CallPeer bobAgain{"bob", "00000000000000b1"};

// Bob's computer crashes, which says no leave, and he joins anew. If he is quick, the link to his
// old device fails only once the new one is connected.
TEST(VoiceRoom, whoeverCrashedAndIsBackHasOneRow) {
    for (const bool isQuick : {false, true}) {
        SCOPED_TRACE(isQuick ? "back before the old link fails" : "back after it failed");
        Room room("alice", true, 30s, 5ms);
        room.connect(carol);
        const auto old = room.connect(bob);
        room.clock->store(room.now + 20);
        const auto comesBack = [&] {
            room.receive(CallSignal::join(), bobAgain, room.now + 20);
            room.engine->report(CallLinkState::connected,
                                room.engineLink(bobAgain).value_or(""));
        };
        if (isQuick) comesBack();
        room.engine->report(CallLinkState::failed, old);
        if (!isQuick) {
            EXPECT_EQ(room.participants(), (std::vector{bob, carol}));
            comesBack();
        }
        EXPECT_EQ(room.participants(), (std::vector{bobAgain, carol}));
        EXPECT_EQ(room.model->state().connection, RoomConnection::connected);

        // Nothing is said for the old link any more, and nobody is heard to go.
        for (int i = 0; i < 6; ++i) room.uptime->pass(50s);
        Room::settle();
        EXPECT_EQ(room.joins().size(), 1u);
        const auto chimes = room.engine->chimes();
        EXPECT_EQ(std::count(chimes.begin(), chimes.end(), CallChime::went), 0);
    }
}

TEST(VoiceRoom, aSecondDeviceThatIsStillThereKeepsItsRow) {
    Room room("alice", true, 30s, 5ms);
    const auto old = room.connect(bob);
    room.clock->store(room.now + 21);
    room.receive(CallSignal::join(), bobAgain, room.now + 20);
    // The device that was there offers to the one that came.
    room.receive(CallSignal::offer(bobAgain, "00000000000000f1", "to the other"), bob,
                 room.now + 21);
    room.engine->report(CallLinkState::connected, room.engineLink(bobAgain).value_or(""));
    room.engine->report(CallLinkState::failed, old);
    EXPECT_EQ(room.participants(), (std::vector{bob, bobAgain}));
    EXPECT_EQ(room.again(), (std::vector{true, false}));
}

TEST(VoiceRoom, anEventOfTheOldDeviceBringsItBackOnlyIfItIsStillThere) {
    Room room("alice", true, 30s, 5ms);
    const auto old = room.connect(bob);
    room.clock->store(room.now + 30);
    room.receive(CallSignal::join(), bobAgain, room.now + 20);
    room.engine->report(CallLinkState::connected, room.engineLink(bobAgain).value_or(""));
    room.engine->report(CallLinkState::failed, old);
    ASSERT_EQ(room.participants(), std::vector{bobAgain});

    const auto failsAfter = [&](Timestamp sentAt, std::size_t offers) {
        room.receive(CallSignal::here(false, 1), bob, sentAt);
        ASSERT_TRUE(eventually([&] { return room.engine->offered().size() == offers; }));
        EXPECT_EQ(room.participants(), (std::vector{bob, bobAgain}));
        room.engine->report(CallLinkState::failed, room.engine->offered().back());
    };
    // One from before the crash that a relay held back opens a link to nobody.
    failsAfter(room.now + 5, 3);
    EXPECT_EQ(room.participants(), std::vector{bobAgain});
    // One from after it shows that both devices are there.
    failsAfter(room.now + 25, 4);
    EXPECT_EQ(room.participants(), (std::vector{bob, bobAgain}));
    EXPECT_EQ(room.links(), (States{CallLinkState::failed, CallLinkState::connected}));
}

TEST(VoiceRoom, theJoinAfterAPauseIsOneOfThoseForALostLink) {
    Room room("alice", true, 30s, 5ms);
    const auto link = room.connect(bob);
    room.uptime->pass(61s);
    room.engine->report(CallLinkState::failed, link);
    EXPECT_TRUE(eventually([&] { return room.joins().size() == 2; }));
    room.uptime->pass(9s);
    Room::settle();
    EXPECT_EQ(room.joins().size(), 2u);
    for (int i = 0; i < 8; ++i) room.uptime->pass(50s);
    EXPECT_TRUE(eventually([&] { return room.again() == std::vector{false}; }));
    EXPECT_EQ(room.joins().size(), 5u);
}

// Two rooms on one group: each says its join, each offers, and one link is left.
TEST(VoiceRoom, bothEndsOfALostLinkComeBackAsOne) {
    auto hub = std::make_shared<test::FakeGroupHub>();
    struct End {
        std::shared_ptr<test::FakeChatService> service = std::make_shared<test::FakeChatService>();
        std::shared_ptr<test::FakeCallEngine> engine = std::make_shared<test::FakeCallEngine>();
        std::shared_ptr<test::FakeUptime> uptime = std::make_shared<test::FakeUptime>();
        std::unique_ptr<VoiceRoom> room;

        std::optional<CallLinkState> link() {
            const auto participants = room->state().participants;
            return participants.size() == 1 ? participants.front().link : std::nullopt;
        }
    };
    End alice, bob;
    for (auto& [name, end] : std::vector<std::pair<std::string, End*>>{{"alice", &alice},
                                                                       {"bob", &bob}}) {
        end->service->setMembers({"alice", "bob"}, group);
        end->service->setHub(hub);
        hub->add(end->service, name);
        VoiceRoom::Timing timing;
        timing.pauseCheck = 5ms;
        end->room = std::make_unique<VoiceRoom>(test::testAccount(name), end->service, end->engine,
                                                timing, VoiceRoom::Clock(), VoiceRoom::MakeId(),
                                                [uptime = end->uptime] { return uptime->read(); });
    }
    alice.room->join(group);
    bob.room->join(group);
    ASSERT_TRUE(eventually([&] { return alice.engine->accepted().size() == 1; }));
    const std::string first = alice.engine->offered().front();
    ASSERT_EQ(bob.engine->answered().size(), 1u);
    alice.engine->report(CallLinkState::connected, first);
    bob.engine->report(CallLinkState::connected, bob.engine->answered().front().first);
    ASSERT_EQ(alice.link(), CallLinkState::connected);
    ASSERT_EQ(bob.link(), CallLinkState::connected);

    alice.engine->report(CallLinkState::failed, first);
    bob.engine->report(CallLinkState::failed, bob.engine->answered().front().first);
    alice.uptime->passed += 1000;
    bob.uptime->passed += 1000;
    ASSERT_TRUE(eventually([&] {
        return alice.engine->accepted().size() + bob.engine->accepted().size() == 2 &&
               alice.link() == CallLinkState::connecting &&
               bob.link() == CallLinkState::connecting;
    }));
    Room::settle();
    // Whichever end offered in the end, the other holds the link that answers it.
    const bool isAlices = alice.engine->accepted().size() == 2;
    End& offering = isAlices ? alice : bob;
    End& answering = isAlices ? bob : alice;
    const std::string offered = offering.engine->accepted().back().first;
    const auto [answered, offer] = answering.engine->answered().back();
    EXPECT_EQ(offer, "offer:" + offered);
    EXPECT_EQ(offering.engine->accepted().back().second, "answer:" + answered);
    offering.engine->report(CallLinkState::connected, offered);
    answering.engine->report(CallLinkState::connected, answered);
    EXPECT_EQ(alice.link(), CallLinkState::connected);
    EXPECT_EQ(bob.link(), CallLinkState::connected);
    alice.room.reset();
    bob.room.reset();
}

TEST(VoiceRoom, aLoudSoundShowsWhoIsSpeaking) {
    Room room;
    const auto toBob = room.connect(bob);
    const auto toCarol = room.connect(carol);
    EXPECT_EQ(room.speaking(), (std::vector{false, false}));
    room.engine->setLoudness(45, toBob);
    room.engine->setLoudness(46, toCarol);
    EXPECT_TRUE(eventually([&] { return room.speaking() == std::vector{true, false}; }));
    room.look();
    EXPECT_EQ(room.speaking(), (std::vector{true, false}));
    room.engine->setLoudness(127, toBob);
    room.engine->setLoudness(0, toCarol);
    EXPECT_TRUE(eventually([&] { return room.speaking() == std::vector{false, true}; }));
    // One that sends no loudness.
    room.engine->setLoudness(std::nullopt, toCarol);
    EXPECT_TRUE(eventually([&] { return room.speaking() == std::vector{false, false}; }));
}

TEST(VoiceRoom, speechHoldsBetweenWords) {
    SpeechWatch speech(4);
    EXPECT_FALSE(speech.isSpeaking());
    const std::vector<std::optional<int>> looks{20, 60, std::nullopt, 60, 60, 60, 45, 46};
    std::vector<bool> shown;
    for (const auto& loudness : looks) {
        speech.look(loudness);
        shown.push_back(speech.isSpeaking());
    }
    EXPECT_EQ(shown, (std::vector{true, true, true, true, false, false, true, true}));
}

TEST(VoiceRoom, aLoudSoundThatStoppedIsNoSpeech) {
    Room room;
    const auto toBob = room.connect(bob);
    room.engine->setLoudness(20, toBob);
    EXPECT_TRUE(eventually([&] { return room.speaking() == std::vector{true}; }));
    room.engine->setArrives(false, true, toBob);
    EXPECT_TRUE(eventually([&] { return room.speaking() == std::vector{false}; }));
    room.engine->setArrives(true, true, toBob);
    EXPECT_TRUE(eventually([&] { return room.speaking() == std::vector{true}; }));
}

TEST(VoiceRoom, onlyAConnectedLinkShowsSpeech) {
    Room room;
    room.receive(CallSignal::join(), bob);
    const auto toBob = room.engineLink(bob).value_or("");
    room.engine->setLoudness(20, toBob);
    std::this_thread::sleep_for(40ms);
    EXPECT_EQ(room.engine->looks(), 0);
    room.engine->report(CallLinkState::connected, toBob);
    EXPECT_TRUE(eventually([&] { return room.speaking() == std::vector{true}; }));
    // It lost its packets, and may go on by itself.
    room.engine->report(CallLinkState::connecting, toBob);
    EXPECT_EQ(room.speaking(), std::vector{false});
    room.engine->report(CallLinkState::connected, toBob);
    EXPECT_TRUE(eventually([&] { return room.speaking() == std::vector{true}; }));
    room.engine->report(CallLinkState::failed, toBob);
    EXPECT_EQ(room.speaking(), std::vector{false});
}

TEST(VoiceRoom, aLinkThatLivesWithoutSoundIsAMutedPersons) {
    Room room;
    const auto toBob = room.connect(bob);
    const auto toCarol = room.connect(carol);
    room.engine->setLoudness(127, toBob);
    room.engine->setLoudness(127, toCarol);
    room.look();
    // Digital silence is what some muted devices send, and some microphones too.
    EXPECT_EQ(room.muted(), (std::vector{false, false}));
    room.engine->setArrives(false, true, toBob);
    room.engine->setArrives(false, false, toCarol);
    EXPECT_TRUE(eventually([&] { return room.muted() == std::vector{true, false}; }));
    room.look();
    EXPECT_EQ(room.muted(), (std::vector{true, false}));
    room.engine->setArrives(true, true, toBob);
    EXPECT_TRUE(eventually([&] { return room.muted() == std::vector{false, false}; }));

    room.engine->setArrives(false, true, toBob);
    EXPECT_TRUE(eventually([&] { return room.muted() == std::vector{true, false}; }));
    room.engine->report(CallLinkState::connecting, toBob);
    EXPECT_EQ(room.muted(), (std::vector{false, false}));
}

TEST(VoiceRoom, aGapInTheSoundIsNoMuteYet) {
    VoiceRoom::Timing timing;
    timing.soundCheck = 2ms;
    timing.mutedAfter = 10min;
    Room room("alice", true, timing);
    const auto toBob = room.connect(bob);
    room.engine->setArrives(false, true, toBob);
    room.look();
    EXPECT_EQ(room.muted(), (std::vector{false}));
}

// The device at the other end was muted before this one came.
TEST(VoiceRoom, aLinkThatNeverBroughtSoundIsAMutedPersonsToo) {
    Room room;
    const auto toBob = room.connect(bob);
    room.engine->setArrives(false, true, toBob);
    room.engine->setLoudness(std::nullopt, toBob);
    EXPECT_TRUE(eventually([&] { return room.muted() == std::vector{true}; }));
}

TEST(VoiceRoom, aMuteTakesASecondWithoutSoundAndASignAmongTheLooks) {
    // After how many looks without sound the person is shown as muted, 0 for never. A sign arrives
    // at the looks named.
    const auto shownAt = [](std::vector<int> signsAt) {
        SoundWatch watch(4, 5);
        CallSound sound{7, 7, 60};
        watch.look(sound);
        for (int look = 1; look <= 20; ++look) {
            if (std::find(signsAt.begin(), signsAt.end(), look) != signsAt.end()) ++sound.signs;
            watch.look(sound);
            if (watch.isMuted()) return look;
        }
        return 0;
    };
    EXPECT_EQ(shownAt({1, 2, 3, 4, 5, 6, 7}), 6);
    EXPECT_EQ(shownAt({2}), 6);
    // A sign from before the sound stopped.
    EXPECT_EQ(shownAt({1}), 0);
    EXPECT_EQ(shownAt({}), 0);
    // A network that comes back: the sound may follow before the next look.
    EXPECT_EQ(shownAt({9}), 10);

    SoundWatch watch(4, 5);
    CallSound sound{7, 7, 60};
    for (int look = 0; look < 8; ++look) {
        ++sound.signs;
        watch.look(sound);
    }
    EXPECT_TRUE(watch.isMuted());
    ++sound.packets;
    watch.look(sound);
    EXPECT_FALSE(watch.isMuted());
    // Neither the signs nor the looks of that mute count for the next gap.
    for (int look = 0; look < 8; ++look) watch.look(sound);
    EXPECT_FALSE(watch.isMuted());
    ++sound.packets;
    watch.look(sound);
    for (int look = 0; look < 4; ++look) {
        ++sound.signs;
        watch.look(sound);
    }
    EXPECT_FALSE(watch.isMuted());
}

TEST(VoiceRoom, thisDeviceShowsItsOwnSpeechWhileItIsHeard) {
    Room room;
    room.engine->setOwnLoudness(20);
    std::this_thread::sleep_for(40ms);
    // Nobody hears it.
    EXPECT_FALSE(room.model->state().isSpeaking);
    room.connect(bob);
    EXPECT_TRUE(eventually([&] { return room.model->state().isSpeaking; }));
    const auto choices = room.model->choices();
    choices->setMuted(true);
    EXPECT_FALSE(room.model->state().isSpeaking);
    room.look();
    EXPECT_FALSE(room.model->state().isSpeaking);
    choices->setMuted(false);
    EXPECT_TRUE(eventually([&] { return room.model->state().isSpeaking; }));
    room.engine->setOwnLoudness(46);
    EXPECT_TRUE(eventually([&] { return !room.model->state().isSpeaking; }));
    room.engine->setOwnLoudness(45);
    EXPECT_TRUE(eventually([&] { return room.model->state().isSpeaking; }));
    room.model->leave();
    EXPECT_FALSE(room.model->state().isSpeaking);
}

TEST(VoiceRoom, nothingListensOutsideARoom) {
    Room room;
    room.engine->setLoudness(20, room.connect(bob));
    EXPECT_TRUE(eventually([&] { return room.speaking() == std::vector{true}; }));
    room.model->leave();
    Room::settle();
    const int looks = room.engine->looks();
    Room::settle();
    EXPECT_EQ(room.engine->looks(), looks);
}

TEST(VoiceRoom, aLookThatFindsNothingNewIsNotTold) {
    Room room;
    const auto toBob = room.connect(bob);
    room.engine->setLoudness(20, toBob);
    EXPECT_TRUE(eventually([&] { return room.speaking() == std::vector{true}; }));
    Room::settle();
    std::atomic<int> told = 0;
    const auto changes = room.model->changes([&](const VoiceRoom::State&) { ++told; });
    room.look();
    EXPECT_EQ(told, 0);
    room.engine->setLoudness(127, toBob);
    EXPECT_TRUE(eventually([&] { return told == 1; }));
}

TEST(CallChoices, holdsWhatIsChosenAndTellsOfChangesAlone) {
    CallChoices choices({{{"bob", 250}, {"carol", 100}}, true, false, true, true, true});
    // A key is held by nobody as the app starts. Whoever was muted or deafened still is.
    EXPECT_EQ(choices.state(),
              (CallChoices::State{{{"bob", 200}}, true, false, false, true, true}));
    int told = 0;
    const auto changes = choices.changes([&](const CallChoices::State&) { ++told; });
    choices.setVolume("bob", 200);
    choices.setPushToTalk(true);
    choices.setMuted(true);
    choices.setDeafened(true);
    choices.release();
    EXPECT_EQ(told, 0);
    choices.setMuted(false);
    EXPECT_EQ(told, 1);
    told = 0;
    choices.setVolume("bob", 100);
    choices.setVolume("carol", -5);
    EXPECT_EQ(choices.state().volumes, (std::map<std::string, int>{{"carol", 0}}));
    choices.press();
    choices.press();
    EXPECT_EQ(told, 3);
    EXPECT_EQ(choices.state().talking(), Talking::held);
    choices.setPushToTalk(false);
    EXPECT_EQ(choices.state().talking(), Talking::open);
    choices.press();
    EXPECT_FALSE(choices.state().isKeyHeld);
    choices.setPushToTalk(true);
    EXPECT_EQ(choices.state().talking(), Talking::closed);
    choices.setDeafened(true);
    choices.forget();
    EXPECT_EQ(choices.state(), CallChoices::State{});
}

TEST(CallChoices, whatGoesOutFollowsTheKeyOrTheSensitivity) {
    using Kind = CallSending::Kind;
    CallChoices choices;
    EXPECT_EQ(choices.state().sending(), (CallSending{Kind::speech, 0}));
    choices.setFindsSpeech(false);
    EXPECT_EQ(choices.state().sending(), (CallSending{Kind::loud, 50}));
    choices.setQuietest(3);
    EXPECT_EQ(choices.state().sending(), (CallSending{Kind::loud, 20}));
    choices.setQuietest(99);
    EXPECT_EQ(choices.state().sending(), (CallSending{Kind::loud, 99}));
    choices.setQuietest(1000);
    EXPECT_EQ(choices.state().sending(), CallSending{});
    choices.setQuietest(40);
    choices.setPushToTalk(true);
    EXPECT_EQ(choices.state().sending(), CallSending{});
    choices.setPushToTalk(false);
    choices.setFindsSpeech(true);
    EXPECT_EQ(choices.state().sending(), (CallSending{Kind::speech, 0}));

    choices.setReleaseDelay(-5ms);
    EXPECT_EQ(choices.state().releaseDelay, 0ms);
    choices.setReleaseDelay(1h);
    EXPECT_EQ(choices.state().releaseDelay, 2s);
    // What a file or a setting said is no more than what a person can pick.
    CallChoices::State kept;
    kept.quietest = 7;
    kept.releaseDelay = 9s;
    kept.isTesting = true;
    kept = CallChoices(kept).state();
    EXPECT_EQ(kept.quietest, 20);
    EXPECT_EQ(kept.releaseDelay, 2s);
    EXPECT_FALSE(kept.isTesting);
}

TEST(CallChoices, aTestClosesTheCallAndIsNoMute) {
    CallChoices choices;
    choices.setTesting(true);
    EXPECT_TRUE(choices.state().isMicrophoneClosed());
    EXPECT_TRUE(choices.state().isSilenced());
    EXPECT_EQ(choices.state().talking(), Talking::closed);
    EXPECT_FALSE(choices.state().isMuted || choices.state().isDeafened);
    // The button still does what it says.
    choices.switchMute();
    EXPECT_TRUE(choices.state().isMuted);
    choices.switchMute();
    EXPECT_FALSE(choices.state().isMuted);
    choices.forget();
    EXPECT_TRUE(choices.state().isTesting);
    choices.setTesting(false);
    EXPECT_EQ(choices.state(), CallChoices::State{});
}

// The table under "Mute and deafen" in design.md.
TEST(CallChoices, muteAndDeafenAreTwoButtonsOverOneMicrophone) {
    CallChoices choices;
    const auto is = [&](bool isMuted, bool isDeafened) {
        const auto now = choices.state();
        const bool isClosed = isMuted || isDeafened;
        return now.isMuted == isMuted && now.isDeafened == isDeafened &&
               now.isMicrophoneClosed() == isClosed &&
               now.talking() == (isClosed ? Talking::closed : Talking::open);
    };
    EXPECT_TRUE(is(false, false));
    choices.switchMute();
    EXPECT_TRUE(is(true, false));
    choices.switchMute();
    EXPECT_TRUE(is(false, false));
    choices.switchDeafen();
    EXPECT_TRUE(is(false, true));
    choices.switchDeafen();
    EXPECT_TRUE(is(false, false));
    // Whoever was muted before they were deafened is so after it.
    choices.switchMute();
    choices.switchDeafen();
    EXPECT_TRUE(is(true, true));
    choices.switchDeafen();
    EXPECT_TRUE(is(true, false));
    // Unmuting ends both.
    for (const bool wasMuted : {false, true}) {
        choices.setMuted(wasMuted);
        choices.setDeafened(true);
        choices.switchMute();
        EXPECT_TRUE(is(false, false));
    }
    // The key of push to talk opens nothing then.
    choices.setPushToTalk(true);
    choices.setDeafened(true);
    choices.press();
    EXPECT_EQ(choices.state().talking(), Talking::closed);
    choices.setDeafened(false);
    EXPECT_EQ(choices.state().talking(), Talking::held);
}

// Whether each participant's volume is this.
std::vector<int> volumes(const Room& room) {
    std::vector<int> out;
    for (const auto& participant : room.model->state().participants)
        out.push_back(participant.volume);
    return out;
}

TEST(VoiceRoom, aPersonsVolumeReachesEveryLinkToThem) {
    Room room;
    auto choices = std::make_shared<CallChoices>();
    choices->setVolume("bob", 40);
    room.model->setChoices(choices);
    const CallPeer bobsOther{"bob", "00000000000000b1"};
    const auto toBob = room.connect(bob);
    const auto toCarol = room.connect(carol);
    EXPECT_TRUE(eventually([&] { return room.engine->volume(toBob) == 40; }));
    EXPECT_EQ(volumes(room), (std::vector{40, 100}));
    choices->setVolume("bob", 180);
    EXPECT_TRUE(eventually([&] { return room.engine->volume(toBob) == 180; }));
    EXPECT_EQ(volumes(room), (std::vector{180, 100}));
    const auto toOther = room.connect(bobsOther);
    EXPECT_TRUE(eventually([&] { return room.engine->volume(toOther) == 180; }));
    // The next link to the same device as well.
    room.engine->report(CallLinkState::failed, toBob);
    room.receive(CallSignal::offer(room.me, "00000000000000f1", "bob's offer"), bob);
    EXPECT_TRUE(eventually([&] {
        return !room.engine->answered().empty() &&
               room.engine->volume(room.engine->answered().back().first) == 180;
    }));
    EXPECT_EQ(room.engine->volume(toCarol), 100);
    // Nobody is told.
    for (const auto& event : room.service->sentEvents())
        EXPECT_EQ(event.content.find("180"), std::string::npos);
}

TEST(VoiceRoom, pushToTalkIsClosedUntilTheKeyIsHeld) {
    Room room;
    auto choices = std::make_shared<CallChoices>();
    room.model->setChoices(choices);
    room.connect(bob);
    room.engine->setOwnLoudness(20);
    EXPECT_EQ(room.model->state().talking, Talking::open);
    EXPECT_TRUE(eventually([&] { return room.model->state().isSpeaking; }));
    choices->setPushToTalk(true);
    EXPECT_FALSE(room.engine->isTalking());
    EXPECT_EQ(room.model->state().talking, Talking::closed);
    EXPECT_FALSE(room.model->state().isSpeaking);
    room.look();
    EXPECT_FALSE(room.model->state().isSpeaking);
    // The microphone is open all the while.
    EXPECT_FALSE(room.engine->isMuted());
    choices->press();
    EXPECT_TRUE(room.engine->isTalking());
    EXPECT_EQ(room.model->state().talking, Talking::held);
    EXPECT_TRUE(eventually([&] { return room.model->state().isSpeaking; }));
    choices->release();
    EXPECT_FALSE(room.engine->isTalking());
    EXPECT_EQ(room.model->state().talking, Talking::closed);
}

TEST(VoiceRoom, theKeyIsHeardByWhoPressesIt) {
    Room room;
    auto choices = std::make_shared<CallChoices>();
    room.model->setChoices(choices);
    auto sounds = [&, seen = room.engine->chimes().size()]() mutable {
        auto all = room.engine->chimes();
        all.erase(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(seen));
        seen += all.size();
        return all;
    };
    using Sounds = std::vector<CallChime>;
    choices->press();
    choices->setPushToTalk(true);
    EXPECT_EQ(sounds(), Sounds{});
    choices->press();
    choices->press();
    EXPECT_EQ(sounds(), Sounds{CallChime::keyDown});
    choices->release();
    choices->release();
    EXPECT_EQ(sounds(), Sounds{CallChime::keyUp});
    choices->setKeyDownSound(false);
    choices->press();
    choices->release();
    EXPECT_EQ(sounds(), Sounds{CallChime::keyUp});
    choices->setKeyUpSound(false);
    choices->setKeyDownSound(true);
    choices->press();
    choices->release();
    EXPECT_EQ(sounds(), Sounds{CallChime::keyDown});
    choices->setKeyUpSound(true);
    choices->setMuted(true);
    choices->press();
    choices->release();
    EXPECT_EQ(sounds(), Sounds{});
    choices->setMuted(false);
    choices->press();
    sounds();
    choices->setPushToTalk(false);
    EXPECT_EQ(sounds(), Sounds{});
}

TEST(VoiceRoom, theEngineIsToldWhatTheMicrophoneSends) {
    Room room;
    auto choices = std::make_shared<CallChoices>();
    choices->setSuppressesNoise(false);
    choices->setReleaseDelay(700ms);
    room.model->setChoices(choices);
    using Kind = CallSending::Kind;
    EXPECT_EQ(room.engine->sending(), (CallSending{Kind::speech, 0}));
    EXPECT_FALSE(room.engine->suppressesNoise());
    EXPECT_EQ(room.engine->talkingDelay(), 700ms);
    choices->setFindsSpeech(false);
    choices->setSuppressesNoise(true);
    choices->setReleaseDelay(0ms);
    EXPECT_EQ(room.engine->sending(), (CallSending{Kind::loud, 50}));
    EXPECT_TRUE(room.engine->suppressesNoise());
    EXPECT_EQ(room.engine->talkingDelay(), 0ms);
}

TEST(VoiceRoom, theOwnMarkShowsOnlyWhatGoesOut) {
    Room room;
    room.connect(bob);
    room.engine->setOwnLoudness(20, false);
    EXPECT_EQ(room.model->microphone(), (MicrophoneLevel{20, false}));
    room.look();
    EXPECT_FALSE(room.model->state().isSpeaking);
    room.engine->setOwnLoudness(20, true);
    EXPECT_TRUE(eventually([&] { return room.model->state().isSpeaking; }));
    room.engine->setOwnLoudness(20, false);
    EXPECT_TRUE(eventually([&] { return !room.model->state().isSpeaking; }));
}

TEST(VoiceRoom, aTestOfTheMicrophoneSilencesTheRoomAndTellsNobody) {
    Room room;
    const auto choices = room.model->choices();
    const auto toBob = room.connect(bob);
    room.engine->setOwnLoudness(20);
    EXPECT_TRUE(eventually([&] { return room.model->state().isSpeaking; }));
    const auto sent = room.service->sentEvents().size();
    const auto chimes = room.engine->chimes().size();
    choices->setTesting(true);
    EXPECT_TRUE(eventually(
        [&] { return room.engine->isMuted() && !room.engine->isPlaying(toBob); }));
    EXPECT_FALSE(room.model->state().isMuted || room.model->state().isDeafened);
    EXPECT_FALSE(room.model->state().isSpeaking);
    room.uptime->passed += 1'000;
    const auto toCarol = room.connect(carol);
    EXPECT_TRUE(eventually([&] { return !room.engine->isPlaying(toCarol); }));
    EXPECT_EQ(room.engine->chimes().size(), chimes);
    choices->setTesting(false);
    EXPECT_TRUE(eventually([&] {
        return !room.engine->isMuted() && room.engine->isPlaying(toBob) &&
               room.engine->isPlaying(toCarol);
    }));
    // Longer than a switch of the hearing takes to be told.
    std::this_thread::sleep_for(50ms);
    for (const auto& event : room.service->sentEvents())
        if (const auto parsed = CallSignal::parse(event.kind, event.content))
            EXPECT_NE(parsed->signal.type, CallSignal::Type::here);
    EXPECT_GT(room.service->sentEvents().size(), sent);
}

TEST(VoiceRoom, aMuteWinsOverThePushToTalkKey) {
    Room room;
    auto choices = std::make_shared<CallChoices>(CallChoices::State{{}, true});
    room.model->setChoices(choices);
    room.connect(bob);
    room.engine->setOwnLoudness(20);
    choices->setMuted(true);
    choices->press();
    EXPECT_EQ(room.model->state().talking, Talking::closed);
    EXPECT_TRUE(eventually([&] { return room.engine->isMuted(); }));
    room.look();
    EXPECT_FALSE(room.model->state().isSpeaking);
    choices->setMuted(false);
    EXPECT_EQ(room.model->state().talking, Talking::held);
}

TEST(VoiceRoom, theEndOfTheRoomLetsGoOfTheKey) {
    Room room;
    auto choices = std::make_shared<CallChoices>(CallChoices::State{{}, true});
    room.model->setChoices(choices);
    choices->press();
    room.model->leave();
    EXPECT_TRUE(eventually([&] { return !choices->state().isKeyHeld; }));
    EXPECT_FALSE(room.engine->isTalking());
    EXPECT_TRUE(choices->state().isPushToTalk);
}

// What this device said of its hearing, and the number of each time.
std::vector<std::pair<bool, std::uint64_t>> told(const Room& room) {
    std::vector<std::pair<bool, std::uint64_t>> out;
    for (const auto& event : room.service->sentEvents())
        if (const auto parsed = CallSignal::parse(event.kind, event.content);
            parsed && parsed->signal.type == CallSignal::Type::here)
            out.emplace_back(parsed->signal.isDeafened, parsed->signal.number);
    return out;
}
using Told = std::vector<std::pair<bool, std::uint64_t>>;

TEST(VoiceRoom, afterALeaveOnlyWhoWasConnectedIsStillNamed) {
    Room room;
    room.connect(bob);
    room.receive(CallSignal::join(), carol);
    ASSERT_TRUE(room.engineLink(carol));
    room.model->leave();
    EXPECT_EQ(room.seen(), std::vector<CallPeer>{bob});
}

TEST(VoiceRoom, whoIsMutedBeforeTheyJoinIsMutedFromTheStart) {
    Room room("alice", false);
    const auto choices = room.model->choices();
    choices->setMuted(true);
    EXPECT_TRUE(room.model->state().isMuted);
    std::atomic<bool> wasOpen = false;
    room.service->onSendEvent([&](const auto&) {
        if (!room.engine->isMuted()) wasOpen = true;
    });
    room.model->join(group);
    room.connect(bob);
    EXPECT_FALSE(wasOpen);
    EXPECT_TRUE(room.model->state().isMuted);
    // And in the next room.
    room.model->join("other");
    EXPECT_TRUE(room.engine->isMuted());
    choices->setMuted(false);
    EXPECT_TRUE(eventually([&] { return !room.engine->isMuted(); }));
}

TEST(VoiceRoom, whoIsDeafenedHearsNobodyAndIsNotHeard) {
    Room room;
    const auto choices = room.model->choices();
    const auto toBob = room.connect(bob);
    room.engine->setOwnLoudness(20);
    EXPECT_TRUE(eventually([&] { return room.model->state().isSpeaking; }));
    choices->setDeafened(true);
    EXPECT_TRUE(room.model->state().isDeafened);
    EXPECT_FALSE(room.model->state().isMuted);
    EXPECT_FALSE(room.model->state().isSpeaking);
    EXPECT_EQ(room.model->state().talking, Talking::closed);
    EXPECT_TRUE(eventually(
        [&] { return room.engine->isMuted() && !room.engine->isPlaying(toBob); }));
    // Nor whoever comes after that, nor the chimes.
    room.uptime->passed += 1'000;
    const auto toCarol = room.connect(carol);
    EXPECT_FALSE(room.engine->isPlaying(toCarol));
    EXPECT_EQ(room.engine->chimes(), std::vector{CallChime::came});
    choices->setDeafened(false);
    EXPECT_TRUE(eventually([&] {
        return !room.engine->isMuted() && room.engine->isPlaying(toBob) &&
               room.engine->isPlaying(toCarol);
    }));
}

TEST(VoiceRoom, aDeafenedDeviceTellsTheRoomOnceForQuickSwitches) {
    VoiceRoom::Timing timing = Room::timing(30s, 5s);
    timing.hereGathers = 100ms;
    Room room("alice", true, timing);
    const auto choices = room.model->choices();
    for (int i = 0; i < 5; ++i) choices->switchDeafen();
    Room::settle();
    EXPECT_EQ(told(room), Told{});
    EXPECT_TRUE(eventually([&] { return told(room) == Told{{true, 1}}; }));
    // A mute is seen in the sound, and nothing is said of it.
    choices->setMuted(true);
    std::this_thread::sleep_for(200ms);
    EXPECT_EQ(told(room), (Told{{true, 1}}));
    choices->setMuted(false);
    EXPECT_TRUE(eventually([&] { return told(room) == Told{{true, 1}, {false, 2}}; }));
}

TEST(VoiceRoom, aSwitchWhileTheLastOneIsStillBeingToldIsToldAfterIt) {
    test::Gate sending;
    Room room;
    room.connect(bob);
    sending.shut();
    room.service->onSending([&] { sending.pass(); });
    room.model->choices()->setDeafened(true);
    ASSERT_TRUE(eventually([&] { return sending.holdsOne(); }));
    room.model->choices()->setDeafened(false);
    // Longer than switches are gathered for.
    Room::settle();
    EXPECT_EQ(told(room), Told{});
    sending.open();
    EXPECT_TRUE(eventually([&] { return told(room) == Told{{true, 1}, {false, 2}}; }));
}

TEST(VoiceRoom, aSwitchCutOffByLeavingStopsNothingInTheNextStay) {
    VoiceRoom::Timing timing = Room::timing(30s, 5s);
    timing.hereGathers = 100ms;
    Room room("alice", true, timing);
    room.connect(bob);
    room.model->choices()->setDeafened(true);
    room.model->leave();
    room.model->join(group);
    room.connect(carol);
    EXPECT_TRUE(eventually([&] { return told(room) == Told{{true, 1}}; }));
}

TEST(VoiceRoom, aSwitchStillBeingToldAtALeaveStopsNothingInTheNextStay) {
    test::Gate sending;
    std::atomic<bool> isFirst = true;
    Room room;
    room.connect(bob);
    sending.shut();
    room.service->onSendEvent([&](const test::FakeChatService::SentEvent& event) {
        if (event.kind == CallSignal::hereKind && isFirst.exchange(false)) sending.pass();
    });
    room.model->choices()->setDeafened(true);
    ASSERT_TRUE(eventually([&] { return sending.holdsOne(); }));
    room.model->leave();
    room.model->join(group);
    room.connect(carol);
    // With numbers of its own.
    EXPECT_TRUE(eventually([&] { return told(room) == Told{{true, 1}}; }));
    sending.open();
}

TEST(VoiceRoom, aJoinStillBeingSentIsNotOvertakenByAHere) {
    std::atomic<bool> isFirst = true;
    Room room("alice", false, 30s, 5ms);
    // On for longer than a quiet device waits.
    room.uptime->passed += 400'000;
    room.service->onSending([&] {
        if (isFirst.exchange(false)) Room::settle();
    });
    room.model->join(group);
    Room::settle();
    EXPECT_EQ(told(room), Told{});
}

TEST(VoiceRoom, whoComesLaterHearsOfTheDeafening) {
    Room room("alice", false);
    room.model->choices()->setDeafened(true);
    room.model->join(group);
    Room::settle();
    // Nobody is there to tell.
    EXPECT_EQ(told(room), Told{});
    room.connect(bob);
    EXPECT_TRUE(eventually([&] { return told(room) == Told{{true, 1}}; }));
    // One that was in the room first and offers.
    room.receive(CallSignal::offer(room.me, "00000000000000f1", "carol's offer"), carol);
    EXPECT_TRUE(eventually([&] { return told(room) == Told{{true, 1}, {true, 2}}; }));
    room.model->choices()->setDeafened(false);
    EXPECT_TRUE(eventually([&] { return told(room).size() == 3; }));
    // Whoever hears has nothing to tell.
    const CallPeer another{"bob", "00000000000000b1"};
    room.connect(another);
    Room::settle();
    EXPECT_EQ(told(room).size(), 3u);
}

TEST(VoiceRoom, aQuietDeviceSaysEveryFiveMinutesThatItIsThere) {
    Room room("alice", true, 30s, 5ms);
    room.connect(bob);
    for (int i = 0; i < 5; ++i) room.uptime->pass(50s);
    room.uptime->pass(49s);
    EXPECT_EQ(told(room), Told{});
    room.uptime->pass(1s);
    EXPECT_TRUE(eventually([&] { return told(room) == Told{{false, 1}}; }));
    // Whatever it sends counts.
    for (int i = 0; i < 5; ++i) room.uptime->pass(50s);
    room.connect(carol);
    for (int i = 0; i < 5; ++i) room.uptime->pass(50s);
    EXPECT_EQ(told(room).size(), 1u);
    // One that no relay took is tried again.
    room.service->setSendFailure(Error(Error::Code::other, "offline"));
    room.uptime->pass(50s);
    Room::settle();
    EXPECT_EQ(told(room).size(), 1u);
    room.service->setSendFailure(std::nullopt);
    EXPECT_TRUE(eventually([&] { return told(room).size() == 2; }));
    Room::settle();
    EXPECT_EQ(told(room).size(), 2u);
    // And one that has no relay to go to.
    room.service->setIsConnected(false);
    room.model->choices()->setDeafened(true);
    Room::settle();
    EXPECT_EQ(told(room).size(), 2u);
    room.service->setIsConnected(true);
    EXPECT_TRUE(eventually([&] { return told(room).size() == 3; }));
    EXPECT_TRUE(told(room).back().first);
}

// Whether each participant is shown as deafened.
std::vector<bool> deafened(const Room& room) {
    std::vector<bool> out;
    for (const auto& participant : room.model->state().participants)
        out.push_back(participant.isDeafened);
    return out;
}

TEST(VoiceRoom, whoSaysTheyAreDeafenedIsShownSo) {
    Room room;
    room.connect(bob);
    room.connect(carol);
    room.receive(CallSignal::here(true, 2), bob);
    EXPECT_TRUE(eventually([&] { return deafened(room) == std::vector{true, false}; }));
    // One that a relay delivers late or twice says nothing new.
    room.receive(CallSignal::here(false, 1), bob);
    room.receive(CallSignal::here(false, 2), bob);
    room.receive(CallSignal::here(false, 3), bob, room.now - 61);
    Room::settle();
    EXPECT_EQ(deafened(room), (std::vector{true, false}));
    room.receive(CallSignal::here(false, 3), bob);
    EXPECT_TRUE(eventually([&] { return deafened(room) == std::vector{false, false}; }));
    // Gone with a member taken out, who may be let in again.
    room.receive(CallSignal::here(true, 4), bob);
    EXPECT_TRUE(eventually([&] { return deafened(room) == std::vector{true, false}; }));
    room.service->setMembers({"alice", "carol"}, group);
    room.service->pushEvent(GroupEvent{"alice", group, GroupStateChanged{}});
    EXPECT_TRUE(eventually([&] { return deafened(room) == std::vector{false}; }));
    room.service->setMembers({"alice", "bob", "carol"}, group);
    room.receive(CallSignal::join(), bob);
    EXPECT_TRUE(eventually([&] { return deafened(room) == std::vector{false, false}; }));
    // And with the room.
    room.receive(CallSignal::here(true, 1), carol);
    EXPECT_TRUE(eventually([&] { return deafened(room) == std::vector{false, true}; }));
    room.model->join("other");
    room.model->join(group);
    room.receive(CallSignal::join(), carol);
    EXPECT_TRUE(eventually([&] { return deafened(room) == std::vector{false}; }));
}

TEST(VoiceRoom, aHereFromAnUnknownDeviceOpensAConnectionAndLeavesAFailedOneAlone) {
    Room room;
    room.receive(CallSignal::here(false, 7), bob);
    const auto toBob = room.engineLink(bob);
    ASSERT_TRUE(toBob);
    room.engine->report(CallLinkState::connected, *toBob);
    room.engine->report(CallLinkState::failed, *toBob);
    room.receive(CallSignal::here(false, 8), bob);
    Room::settle();
    EXPECT_EQ(room.engine->offered().size(), 1u);
    EXPECT_EQ(room.links(), States{CallLinkState::failed});
}

TEST(VoiceRoom, theRecordOfARoomHoldsTwelveMinutes) {
    Room room("alice", false);
    room.receive(CallSignal::join(), bob, room.now - 720);
    room.receive(CallSignal::offer(bob, "00000000000000f1", "to another"), carol);
    EXPECT_TRUE(eventually([&] { return room.seen() == std::vector{bob, carol}; }));
    const CallPeer another{"bob", "00000000000000b1"};
    room.receive(CallSignal::join(), another, room.now - 721);
    room.receive(CallSignal::join(), another, room.now + 61);
    Room::settle();
    EXPECT_EQ(room.seen(), (std::vector{bob, carol}));
    *room.clock += 1;
    EXPECT_TRUE(eventually([&] { return room.seen() == std::vector{carol}; }));
    // What it says later keeps it there, and an older event that comes late does not.
    *room.clock += 600;
    room.receive(CallSignal::here(true, 1), carol);
    EXPECT_EQ(room.seen(), std::vector{carol});
    *room.clock += 719;
    Room::settle();
    EXPECT_EQ(room.seen(), std::vector<CallPeer>{});
    room.receive(CallSignal::here(true, 1), carol, *room.clock);
    EXPECT_TRUE(eventually([&] { return room.seen() == std::vector{carol}; }));
    room.receive(CallSignal::here(false, 2), carol, *room.clock - 600);
    *room.clock += 720;
    Room::settle();
    EXPECT_EQ(room.seen(), std::vector{carol});
    *room.clock += 1;
    EXPECT_TRUE(eventually([&] { return room.seen().empty(); }));
}

TEST(VoiceRoom, theCallSaysHowItIsOverAllConnections) {
    Room room("alice", true, 30s, 5ms);
    const auto connection = [&] { return room.model->state().connection; };
    EXPECT_EQ(connection(), RoomConnection::alone);
    const auto toBob = room.connect(bob);
    EXPECT_EQ(connection(), RoomConnection::connected);
    room.receive(CallSignal::join(), carol);
    const auto toCarol = room.engineLink(carol).value_or("");
    EXPECT_TRUE(eventually([&] { return connection() == RoomConnection::connecting; }));
    // One that never was connected is not tried again.
    room.engine->report(CallLinkState::failed, toCarol);
    EXPECT_EQ(connection(), RoomConnection::incomplete);
    room.engine->report(CallLinkState::failed, toBob);
    EXPECT_EQ(connection(), RoomConnection::connectingAgain);
    for (const auto& peer : {bob, carol}) room.receive(CallSignal::leave(), peer);
    EXPECT_TRUE(eventually([&] { return connection() == RoomConnection::alone; }));
}

using Chimed = std::vector<CallChime>;

TEST(VoiceRoom, aChimeSaysWhoComesAndWhoGoes) {
    Room room;
    room.receive(CallSignal::join(), bob);
    const auto toBob = room.engineLink(bob).value_or("");
    Room::settle();
    // Not before they can be heard.
    EXPECT_EQ(room.engine->chimes(), Chimed{});
    room.engine->report(CallLinkState::connected, toBob);
    EXPECT_EQ(room.engine->chimes(), Chimed{CallChime::came});
    room.receive(CallSignal::leave(), bob);
    EXPECT_TRUE(eventually(
        [&] { return room.engine->chimes() == Chimed{CallChime::came, CallChime::went}; }));
    // One who never was heard goes without.
    room.uptime->passed += 1'000;
    room.receive(CallSignal::join(), carol);
    room.engineLink(carol);
    room.receive(CallSignal::leave(), carol);
    EXPECT_TRUE(eventually([&] { return room.participants().empty(); }));
    EXPECT_EQ(room.engine->chimes().size(), 2u);
}

TEST(VoiceRoom, whoIsThereAlreadyComesWithoutAChime) {
    Room room("alice", false);
    room.receive(CallSignal::join(), bob);
    EXPECT_TRUE(eventually([&] { return room.seen() == std::vector{bob}; }));
    room.model->join(group);
    // Carol's join was sent before this device's own, and reached it late.
    room.receive(CallSignal::join(), carol, room.now - 5);
    room.receive(CallSignal::join(), bob);
    room.engine->report(CallLinkState::connected, room.engineLink(bob).value_or(""));
    room.engine->report(CallLinkState::connected, room.engineLink(carol).value_or(""));
    // One that offers, as a device does that was in the room first.
    const CallPeer third{"carol", "00000000000000c1"};
    room.receive(CallSignal::offer(room.me, "00000000000000f1", "an offer"), third);
    EXPECT_TRUE(eventually([&] { return room.engine->answered().size() == 1; }));
    room.engine->report(CallLinkState::connected, room.engine->answered().front().first);
    EXPECT_EQ(room.links().size(), 3u);
    EXPECT_EQ(room.engine->chimes(), Chimed{});
    room.receive(CallSignal::leave(), bob);
    EXPECT_TRUE(eventually([&] { return room.engine->chimes() == Chimed{CallChime::went}; }));
}

TEST(VoiceRoom, aConnectionThatComesBackMakesNoChime) {
    Room room;
    const auto toBob = room.connect(bob);
    ASSERT_EQ(room.engine->chimes(), Chimed{CallChime::came});
    room.uptime->passed += 5'000;
    room.engine->report(CallLinkState::failed, toBob);
    room.receive(CallSignal::join(), bob);
    EXPECT_TRUE(eventually([&] { return room.engine->offered().size() == 2; }));
    room.engine->report(CallLinkState::connected, room.engine->offered().back());
    EXPECT_TRUE(eventually([&] { return room.links() == States{CallLinkState::connected}; }));
    EXPECT_EQ(room.engine->chimes(), Chimed{CallChime::came});
}

TEST(VoiceRoom, severalAtOnceMakeOneChime) {
    Room room;
    room.connect(bob);
    room.connect(carol);
    EXPECT_EQ(room.engine->chimes(), Chimed{CallChime::came});
    // Those who are out of the group go as well.
    room.service->setMembers({"alice"}, group);
    room.service->pushEvent(GroupEvent{"alice", group, GroupStateChanged{}});
    EXPECT_TRUE(eventually([&] { return room.participants().empty(); }));
    EXPECT_EQ(room.engine->chimes(), (Chimed{CallChime::came, CallChime::went}));
    room.service->setMembers({"alice", "bob", "carol"}, group);
    room.service->pushEvent(GroupEvent{"alice", group, GroupStateChanged{}});
    room.uptime->passed += 1'000;
    const CallPeer another{"bob", "00000000000000b1"};
    room.connect(another);
    EXPECT_EQ(room.engine->chimes(),
              (Chimed{CallChime::came, CallChime::went, CallChime::came}));
}

TEST(VoiceRoom, ownComingAndGoingAndSwitchedOffChimesMakeNone) {
    Room room;
    auto choices = std::make_shared<CallChoices>();
    choices->setChimes(false);
    room.model->setChoices(choices);
    room.connect(bob);
    room.receive(CallSignal::leave(), bob);
    EXPECT_TRUE(eventually([&] { return room.participants().empty(); }));
    choices->setChimes(true);
    room.model->leave();
    room.model->join(group);
    Room::settle();
    EXPECT_EQ(room.engine->chimes(), Chimed{});
}

TEST(VoiceRoom, theRoomLeavesWhenItGoesAway) {
    Room room;
    room.model.reset();
    EXPECT_EQ(room.sentContents(CallSignal::leaveKind).size(), 1u);
    EXPECT_EQ(room.engine->stopCount(), 1);
    EXPECT_EQ(room.service->openEventFeeds(), 0);
    EXPECT_EQ(room.engine->openFeeds(), 0);
    EXPECT_EQ(room.engine->openScreenFeeds(), 0);
}

TEST(VoiceRoom, aConnectionBeingMadeIsToldBeforeOneThatFailed) {
    const auto device = [](CallLinkState link) {
        VoiceRoom::Participant participant;
        participant.link = link;
        return participant;
    };
    const auto failed = device(CallLinkState::failed);
    auto other = device(CallLinkState::connecting);
    EXPECT_EQ(roomConnection(std::vector{failed, other}), RoomConnection::connecting);
    other.isConnectingAgain = true;
    EXPECT_EQ(roomConnection(std::vector{failed, other}), RoomConnection::connectingAgain);
    other = device(CallLinkState::connected);
    EXPECT_EQ(roomConnection(std::vector{failed, other}), RoomConnection::incomplete);
}

TEST(CallSignal, signalsSurviveTheirWireFormat) {
    const std::vector<CallSignal> signals{
        CallSignal::join(), CallSignal::leave(),
        CallSignal::offer(bob, "00000000000000f1", "v=0\r\na=x\r\n"),
        CallSignal::answer(carol, "00000000000000f2", "v=0\r\n"),
        CallSignal::here(true, 1), CallSignal::here(false, CallSignal::maxNumber),
    };
    for (const auto& signal : signals) {
        auto parsed = CallSignal::parse(signal.kind(), signal.content("00000000000000a0"));
        ASSERT_TRUE(parsed);
        EXPECT_EQ(parsed->session, "00000000000000a0");
        EXPECT_EQ(parsed->signal, signal);
    }
    EXPECT_EQ(CallSignal::join().content("00000000000000a0"),
              R"({"session":"00000000000000a0","v":1})");
    EXPECT_EQ(CallSignal::offer(bob, "00000000000000f1", "v=0\r\n").content("00000000000000a0"),
              R"({"link":"00000000000000f1","sdp":"v=0\r\n","session":"00000000000000a0",)"
              R"("to":{"account":"bob","session":"00000000000000b0"},"v":1})");
    EXPECT_EQ(CallSignal::here(true, 3).content("00000000000000a0"),
              R"({"deafened":true,"n":3,"session":"00000000000000a0","v":1})");
    EXPECT_TRUE(CallSignal::isId(CallSignal::randomId()));
    EXPECT_NE(CallSignal::randomId(), CallSignal::randomId());

    const auto join = CallSignal::joinKind;
    EXPECT_FALSE(CallSignal::parse(9, R"({"session":"00000000000000a0","v":1})"));
    EXPECT_FALSE(CallSignal::parse(join, R"({"session":"00000000000000a0","v":2})"));
    EXPECT_FALSE(CallSignal::parse(join, R"({"session":"00000000000000A0","v":1})"));
    EXPECT_FALSE(CallSignal::parse(join, R"({"session":"a0","v":1})"));
    EXPECT_FALSE(CallSignal::parse(join, "not json"));
    EXPECT_FALSE(CallSignal::parse(CallSignal::offerKind, R"({"session":"00000000000000a0","v":1})"));
    EXPECT_LT((CallPeer{"a", "f"}), (CallPeer{"b", "0"}));
    EXPECT_LT((CallPeer{"a", "0"}), (CallPeer{"a", "f"}));
}

TEST(CallSignal, aHereWithoutItsFieldsIsNone) {
    const auto read = [](const std::string& fields) {
        return CallSignal::parse(CallSignal::hereKind,
                                 "{" + fields + R"("session":"00000000000000a0","v":1})");
    };
    EXPECT_TRUE(read(R"("deafened":false,"n":1.0,"later":[],)"));
    for (const std::string fields :
         {"", R"("deafened":true,)", R"("n":1,)", R"("deafened":1,"n":1,)",
          R"("deafened":"true","n":1,)", R"("deafened":null,"n":1,)", R"("deafened":true,"n":0,)",
          R"("deafened":true,"n":-1,)", R"("deafened":true,"n":1.5,)",
          R"("deafened":true,"n":"1",)", R"("deafened":true,"n":1e999,)",
          R"("deafened":true,"n":9007199254740992,)"})
        EXPECT_FALSE(read(fields)) << fields;
}

TEST(CallSignal, aKindBesideTheRoomsOwnIsNone) {
    const auto whole =
        CallSignal::answer(bob, "00000000000000f1", "v=0\r\n").content("00000000000000a0");
    EXPECT_TRUE(CallSignal::parse(CallSignal::answerKind, whole));
    EXPECT_FALSE(CallSignal::parse(CallSignal::joinKind - 1, whole));
    EXPECT_FALSE(CallSignal::parse(CallSignal::hereKind + 1, whole));
}

// What another platform's encoder may write: other key orders, spaces, escapes and fields this
// build does not know.
TEST(CallSignal, anyValidJsonOfTheRightShapeIsRead) {
    auto parsed = CallSignal::parse(
        CallSignal::answerKind,
        "{ \"v\" : 1, \"extra\": [1, {\"x\": null}], \"to\": {\"session\": \"00000000000000b0\", "
        "\"account\": \"bob\"}, \"session\": \"00000000000000a0\", \"link\": "
        "\"00000000000000f1\", \"sdp\": \"v=0\\r\\na=\\u0041\\/\\\"\" }");
    ASSERT_TRUE(parsed);
    EXPECT_EQ(parsed->signal, CallSignal::answer(bob, "00000000000000f1", "v=0\r\na=A/\""));
    const auto join = CallSignal::joinKind;
    EXPECT_TRUE(CallSignal::parse(join, R"({"session":"00000000000000a0","v":1,"to":null})"));
    EXPECT_FALSE(CallSignal::parse(join, R"({"session":"00000000000000a0","v":1,"link":5})"));
    EXPECT_FALSE(CallSignal::parse(join, R"({"session":"00000000000000a0","v":"1"})"));
    EXPECT_FALSE(CallSignal::parse(join, R"({"session":"00000000000000a0","v":1} x)"));
    EXPECT_FALSE(CallSignal::parse(join, R"({"session":"00000000000000a0","v":01})"));
    EXPECT_FALSE(CallSignal::parse(join, "{\"session\":\"00000000000000a0\n\",\"v\":1}"));
    const std::string longSdp(CallSignal::maxDescriptionBytes + 1, 'x');
    EXPECT_FALSE(CallSignal::parse(CallSignal::offerKind,
                                   CallSignal::offer(bob, "00000000000000f1", longSdp)
                                       .content("00000000000000a0")));
    std::string deep = std::string(100, '[') + std::string(100, ']');
    EXPECT_FALSE(CallSignal::parse(join, R"({"session":"00000000000000a0","v":1,"x":)" + deep + "}"));
}

}  // namespace
}  // namespace kannu
