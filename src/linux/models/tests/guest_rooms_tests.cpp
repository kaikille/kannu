#include <gtest/gtest.h>

#include <QElapsedTimer>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QThread>
#include <QWebSocket>
#include <QWebSocketServer>

#include <atomic>
#include <ctime>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "eventually.h"
#include "fake_call_engine.h"
#include "fake_chat_service.h"
#include "fake_guest_room_transport.h"
#include "guest_test_rooms.h"
#include "held_pool.h"
#include "shown.h"
#include "kannu/guest_room_call.h"
#include "kannu/configuration.h"
#include "kannu/guest_rooms.h"
#include "kannu/models/guest_rooms_model.h"
#include "kannu/models/relay_guest_room_transport.h"
#include "kannu/models/session_model.h"
#include "kannu/voice_room.h"

namespace kannu::models {
namespace {

using namespace std::chrono_literals;
using test::eventually;
using test::FakeCallEngine;
using test::FakeChatService;
using test::FakeGroupHub;
using test::FakeGuestRelay;
using test::FakeGuestRoomTransport;
using test::shown;
using test::testAccount;

const char* const group = "group";

std::int64_t now() { return std::int64_t(std::time(nullptr)); }

// A relay on 127.0.0.1, on a thread of its own: it hands every event it takes to every
// connection that asked for events, as a relay does for a room's filter, and checks nothing.
class LoopbackRelay {
public:
    enum class Answer { takes, refuses, nothing };

    LoopbackRelay() : host_(new Host) {
        host_->moveToThread(&thread_);
        QObject::connect(&thread_, &QThread::finished, host_, &QObject::deleteLater);
        thread_.start();
        onHost([this] { host_->listen(); });
    }
    ~LoopbackRelay() {
        onHost([this] { host_->close(); });
        thread_.quit();
        thread_.wait();
    }

    std::string url() {
        std::string url;
        onHost([&] { url = "ws://127.0.0.1:" + std::to_string(host_->server->serverPort()); });
        return url;
    }
    void setAnswer(Answer answer) {
        onHost([&] { host_->answer = answer; });
    }
    // The connections that asked for events now, and every connection so far.
    int subscribers() {
        int count = 0;
        onHost([&] { count = int(host_->subscriptions.size()); });
        return count;
    }
    int connections() {
        int count = 0;
        onHost([&] { count = host_->accepted; });
        return count;
    }
    void dropAll() {
        onHost([this] { host_->dropAll(); });
    }
    // Holds the relay's thread until release, as a relay slow to answer would be.
    void hold() {
        QMetaObject::invokeMethod(
            host_, [released = released_.get_future().share()] { released.wait(); },
            Qt::QueuedConnection);
    }
    void release() { released_.set_value(); }
    // Says a text to every subscriber.
    void say(const QString& text) {
        onHost([&] {
            for (const auto& [socket, subscription] : host_->subscriptions)
                socket->sendTextMessage(text);
        });
    }
    // Hands an event to every subscriber as it is, as if another device had sent it.
    void hand(const GuestRoomEvent& event) {
        const QJsonObject object =
            QJsonDocument::fromJson(QByteArray::fromStdString(event.json())).object();
        onHost([&] { host_->hand(object); });
    }

private:
    struct Host : QObject {
        QWebSocketServer* server = nullptr;
        std::map<QWebSocket*, QString> subscriptions;
        std::vector<QWebSocket*> sockets;
        Answer answer = Answer::takes;
        int accepted = 0;

        void listen() {
            server = new QWebSocketServer("loopback relay", QWebSocketServer::NonSecureMode, this);
            QObject::connect(server, &QWebSocketServer::newConnection, this, [this] {
                while (QWebSocket* socket = server->nextPendingConnection()) {
                    ++accepted;
                    sockets.push_back(socket);
                    QObject::connect(socket, &QWebSocket::textMessageReceived, this,
                                     [this, socket](const QString& text) { take(socket, text); });
                    QObject::connect(socket, &QWebSocket::disconnected, this, [this, socket] {
                        forget(socket);
                        socket->deleteLater();
                    });
                }
            });
            server->listen(QHostAddress::LocalHost, 0);
        }

        void take(QWebSocket* socket, const QString& text) {
            const QJsonArray message = QJsonDocument::fromJson(text.toUtf8()).array();
            const QString type = message.at(0).toString();
            if (type == "REQ") {
                subscriptions[socket] = message.at(1).toString();
            } else if (type == "EVENT") {
                const QJsonObject event = message.at(1).toObject();
                if (answer == Answer::nothing) return;
                const bool takes = answer == Answer::takes;
                socket->sendTextMessage(QString::fromUtf8(
                    QJsonDocument(QJsonArray{"OK", event.value("id"), takes,
                                             takes ? "" : "blocked: not here"})
                        .toJson(QJsonDocument::Compact)));
                if (takes) hand(event);
            }
        }

        void hand(const QJsonObject& event) {
            for (const auto& [socket, subscription] : subscriptions)
                socket->sendTextMessage(QString::fromUtf8(
                    QJsonDocument(QJsonArray{"EVENT", subscription, event})
                        .toJson(QJsonDocument::Compact)));
        }

        void forget(QWebSocket* socket) {
            subscriptions.erase(socket);
            std::erase(sockets, socket);
        }

        void dropAll() {
            for (QWebSocket* socket : std::vector<QWebSocket*>(sockets)) {
                forget(socket);
                socket->disconnect(this);
                socket->abort();
                socket->deleteLater();
            }
        }

        void close() {
            dropAll();
            server->close();
        }
    };

    void onHost(const std::function<void()>& body) {
        QMetaObject::invokeMethod(host_, body, Qt::BlockingQueuedConnection);
    }

    QThread thread_;
    Host* host_;
    std::promise<void> released_;
};

// What a transport handed its room, in order.
class Heard {
public:
    std::function<void(const GuestRoomEvent&)> feed() {
        return [this](const GuestRoomEvent& event) {
            std::lock_guard lock(mutex_);
            ids_.push_back(event.id);
        };
    }
    std::vector<std::string> ids() {
        std::lock_guard lock(mutex_);
        return ids_;
    }

private:
    std::mutex mutex_;
    std::vector<std::string> ids_;
};

GuestRoomEvent eventOf(unsigned sender, const std::string& roomId = test::roomId,
                       const std::string& content = "aGVsbG8=") {
    return *GuestRoomEvent::make(content, roomId, test::numberedKey(sender), now());
}

RelayGuestRoomTransport::Timing quick() {
    RelayGuestRoomTransport::Timing timing;
    timing.takeTimeout = 2s;
    timing.retryDelay = 50ms;
    return timing;
}

// How long a call took, in milliseconds.
template <typename Body>
qint64 timed(Body body) {
    QElapsedTimer timer;
    timer.start();
    body();
    return timer.elapsed();
}

bool failsUnreachable(RelayGuestRoomTransport& transport, const GuestRoomEvent& event) {
    try {
        transport.send(event);
    } catch (const Error& error) {
        return error.code() == Error::Code::guestRelaysUnreachable;
    }
    return false;
}

TEST(RelayGuestRoomTransport, anEventOneDeviceSendsReachesTheOthersInTheRoom) {
    LoopbackRelay relay;
    RelayGuestRoomTransport sender({relay.url()}, quick());
    RelayGuestRoomTransport receiver({relay.url()}, quick());
    Heard heard;
    sender.open(test::roomId, [](const GuestRoomEvent&) {});
    receiver.open(test::roomId, heard.feed());
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 2; }));

    const GuestRoomEvent event = eventOf(1);
    sender.send(event);
    ASSERT_TRUE(eventually([&] { return heard.ids().size() == 1; }));
    EXPECT_EQ(heard.ids().front(), event.id);
}

TEST(RelayGuestRoomTransport, aSendWaitsForAConnectionStillOpening) {
    LoopbackRelay relay;
    const std::string url = relay.url();
    relay.hold();
    RelayGuestRoomTransport transport({url}, quick());
    Heard heard;
    transport.open(test::roomId, heard.feed());
    const GuestRoomEvent event = eventOf(1);
    std::atomic<bool> failed = true;
    std::thread sending([&] { failed = failsUnreachable(transport, event); });
    std::this_thread::sleep_for(100ms);
    relay.release();
    sending.join();
    EXPECT_FALSE(failed);
    EXPECT_TRUE(eventually([&] { return heard.ids() == std::vector<std::string>{event.id}; }));
}

TEST(RelayGuestRoomTransport, onlyWholeSignedEventsOfTheRoomArriveAndEachOnce) {
    LoopbackRelay relay;
    RelayGuestRoomTransport transport({relay.url()}, quick());
    Heard heard;
    transport.open(test::roomId, heard.feed());
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1; }));

    GuestRoomEvent altered = eventOf(2);
    altered.content = "aGVsbG9v";
    relay.hand(altered);
    relay.hand(eventOf(3, std::string(64, 'a')));
    const GuestRoomEvent sound = eventOf(4);
    relay.hand(sound);
    relay.hand(sound);
    ASSERT_TRUE(eventually([&] { return !heard.ids().empty(); }));
    std::this_thread::sleep_for(100ms);
    EXPECT_EQ(heard.ids(), std::vector<std::string>{sound.id});
}

TEST(RelayGuestRoomTransport, anEventEveryRelayRefusesFailsAtOnce) {
    LoopbackRelay first;
    LoopbackRelay second;
    first.setAnswer(LoopbackRelay::Answer::refuses);
    second.setAnswer(LoopbackRelay::Answer::refuses);
    auto timing = quick();
    timing.takeTimeout = 10s;
    RelayGuestRoomTransport transport({first.url(), second.url()}, timing);
    transport.open(test::roomId, [](const GuestRoomEvent&) {});
    ASSERT_TRUE(eventually([&] { return first.subscribers() == 1 && second.subscribers() == 1; }));
    EXPECT_LT(timed([&] { EXPECT_TRUE(failsUnreachable(transport, eventOf(1))); }), 2000);
}

TEST(RelayGuestRoomTransport, oneRelayTakingTheEventIsEnough) {
    LoopbackRelay refusing;
    LoopbackRelay taking;
    refusing.setAnswer(LoopbackRelay::Answer::refuses);
    RelayGuestRoomTransport transport({refusing.url(), taking.url()}, quick());
    transport.open(test::roomId, [](const GuestRoomEvent&) {});
    ASSERT_TRUE(eventually([&] { return taking.subscribers() == 1; }));
    EXPECT_NO_THROW(transport.send(eventOf(1)));
}

TEST(RelayGuestRoomTransport, anEventNoRelayAnswersFailsAfterTheTimeout) {
    LoopbackRelay relay;
    relay.setAnswer(LoopbackRelay::Answer::nothing);
    auto timing = quick();
    timing.takeTimeout = 300ms;
    RelayGuestRoomTransport transport({relay.url()}, timing);
    transport.open(test::roomId, [](const GuestRoomEvent&) {});
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1; }));
    const qint64 took = timed([&] { EXPECT_TRUE(failsUnreachable(transport, eventOf(1))); });
    EXPECT_GE(took, 290);
    EXPECT_LT(took, 2000);
}

TEST(RelayGuestRoomTransport, aRelayThatCannotBeReachedFailsTheSendWithoutTheTimeout) {
    std::string closed;
    {
        LoopbackRelay gone;
        closed = gone.url();
    }
    auto timing = quick();
    timing.takeTimeout = 10s;
    RelayGuestRoomTransport transport({closed}, timing);
    transport.open(test::roomId, [](const GuestRoomEvent&) {});
    EXPECT_LT(timed([&] { EXPECT_TRUE(failsUnreachable(transport, eventOf(1))); }), 2000);
}

TEST(RelayGuestRoomTransport, aDroppedConnectionIsOpenedAgainAndAsksForTheRoomAgain) {
    LoopbackRelay relay;
    RelayGuestRoomTransport transport({relay.url()}, quick());
    Heard heard;
    transport.open(test::roomId, heard.feed());
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1; }));

    relay.dropAll();
    ASSERT_TRUE(eventually([&] { return relay.connections() == 2 && relay.subscribers() == 1; }));
    const GuestRoomEvent event = eventOf(1);
    transport.send(event);
    EXPECT_TRUE(eventually([&] { return heard.ids() == std::vector<std::string>{event.id}; }));
}

TEST(RelayGuestRoomTransport, aMessageOverOneMegabyteEndsTheConnection) {
    LoopbackRelay relay;
    RelayGuestRoomTransport transport({relay.url()}, quick());
    Heard heard;
    transport.open(test::roomId, heard.feed());
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1; }));

    relay.say(QString(1 << 20, 'a'));
    const GuestRoomEvent first = eventOf(1);
    relay.hand(first);
    ASSERT_TRUE(eventually([&] { return heard.ids() == std::vector<std::string>{first.id}; }));
    EXPECT_EQ(relay.connections(), 1);

    relay.say(QString((1 << 20) + 1, 'a'));
    ASSERT_TRUE(eventually([&] { return relay.connections() == 2 && relay.subscribers() == 1; }));
    const GuestRoomEvent second = eventOf(2);
    relay.hand(second);
    EXPECT_TRUE(eventually([&] { return heard.ids().size() == 2; }));
}

TEST(RelayGuestRoomTransport, closingFailsASendStillWaitingAndEndsTheConnections) {
    LoopbackRelay relay;
    relay.setAnswer(LoopbackRelay::Answer::nothing);
    auto timing = quick();
    timing.takeTimeout = 10s;
    RelayGuestRoomTransport transport({relay.url()}, timing);
    transport.open(test::roomId, [](const GuestRoomEvent&) {});
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1; }));

    std::atomic<bool> failed = false;
    std::thread sending([&] { failed = failsUnreachable(transport, eventOf(1)); });
    std::this_thread::sleep_for(100ms);
    transport.close();
    sending.join();
    EXPECT_TRUE(failed);
    EXPECT_TRUE(eventually([&] { return relay.subscribers() == 0; }));
    EXPECT_TRUE(failsUnreachable(transport, eventOf(2)));
}

TEST(RelayGuestRoomTransport, nothingArrivesOnceClosed) {
    LoopbackRelay relay;
    RelayGuestRoomTransport transport({relay.url()}, quick());
    Heard heard;
    transport.open(test::roomId, heard.feed());
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1; }));
    transport.close();
    relay.hand(eventOf(1));
    std::this_thread::sleep_for(100ms);
    EXPECT_TRUE(heard.ids().empty());
}

// One member's device, its guest rooms over a relay in memory and a group the fake hub carries.
struct Member {
    Member(const std::string& name, std::shared_ptr<FakeGuestRelay> relay,
           std::shared_ptr<FakeGroupHub> hub, GuestRoomTiming timing = {})
        : account(testAccount(name)) {
        service->setMembers({"alice", "bob"}, group);
        service->setHub(hub);
        hub->add(service, name);
        auto call = std::make_shared<GuestRoomCall>(
            engine,
            [relay = std::move(relay)] { return std::make_shared<FakeGuestRoomTransport>(relay); },
            timing);
        model = std::make_unique<GuestRoomsModel>(
            std::make_shared<GuestRooms>(account, service, std::move(call)));
    }

    QModelIndex row(int at = 0) { return model->participants()->index(at); }

    Account account;
    std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
    std::shared_ptr<FakeCallEngine> engine = std::make_shared<FakeCallEngine>();
    std::unique_ptr<GuestRoomsModel> model;
};

struct Group {
    std::shared_ptr<FakeGuestRelay> relay = std::make_shared<FakeGuestRelay>();
    std::shared_ptr<FakeGroupHub> hub = std::make_shared<FakeGroupHub>();
    Member alice{"alice", relay, hub};
    // Knows soon that it is alone.
    Member bob{"bob", relay, hub, {.connectTimeout = 200ms}};
};

// The room's code from the link a model shows.
GuestRoomCode codeOf(const QString& link) {
    return *GuestRoomCode::read(link.section('#', -1).toStdString());
}

TEST(GuestRoomsModel, aMadeRoomShowsItsLinkToEveryMemberAndAnotherJoinsAsAHost) {
    Group members;
    const auto connection = shown(*members.alice.model, &GuestRoomsModel::connection,
                                  &GuestRoomsModel::connectionChanged);
    const auto isDeafened = shown(*members.alice.model, &GuestRoomsModel::isDeafened,
                                  &GuestRoomsModel::isDeafenedChanged);
    members.alice.model->make(group);
    ASSERT_TRUE(eventually([&] {
        return members.alice.model->joinedGroupId() == group && !members.alice.model->isWorking();
    }));
    const QString link = members.alice.model->links().value(group).toString();
    EXPECT_TRUE(link.startsWith(QString(Configuration::guestPage) + "/#"));
    ASSERT_TRUE(eventually([&] { return members.bob.model->links().value(group) == link; }));
    EXPECT_EQ(members.bob.model->joinedGroupId(), "");

    members.bob.model->join(group);
    ASSERT_TRUE(eventually([&] {
        return members.alice.model->participants()->count() == 1 &&
               members.bob.model->participants()->count() == 1 &&
               members.bob.model->joinedGroupId() == group;
    }));
    EXPECT_EQ(members.alice.row().data(GuestParticipantRows::Name).toString().toStdString(),
              members.bob.account.displayName);
    EXPECT_TRUE(members.alice.row().data(GuestParticipantRows::IsHost).toBool());
    EXPECT_TRUE(members.bob.row().data(GuestParticipantRows::IsHost).toBool());
    EXPECT_EQ(members.alice.row().data(GuestParticipantRows::Link).value<KannuEnums::LinkState>(),
              KannuEnums::LinkState::Connecting);

    EXPECT_TRUE(
        eventually([&] { return *connection == KannuEnums::RoomConnection::Connecting; }));

    members.alice.model->setMuted(true);
    EXPECT_TRUE(eventually([&] { return members.alice.model->isMuted(); }));
    members.alice.model->setDeafened(true);
    EXPECT_TRUE(eventually([&] { return *isDeafened; }));
    members.alice.model->setMuted(false);
    EXPECT_TRUE(eventually([&] {
        return !*isDeafened && !members.alice.model->isMuted();
    }));

    members.alice.model->end();
    ASSERT_TRUE(eventually([&] {
        return members.bob.model->joinedGroupId().isEmpty() && members.bob.model->links().isEmpty();
    }));
    EXPECT_TRUE(eventually([&] { return members.alice.model->links().isEmpty(); }));
    EXPECT_EQ(members.alice.model->joinedGroupId(), "");
    EXPECT_EQ(members.alice.model->error(), KannuEnums::ErrorCode::None);
}

TEST(GuestRoomsModel, aHostSilencesAndRemovesAGuestFromItsRow) {
    Group members;
    members.alice.model->make(group);
    ASSERT_TRUE(eventually([&] { return !members.alice.model->links().isEmpty(); }));
    const GuestRoom visited =
        GuestRoom::open(codeOf(members.alice.model->links().value(group).toString()));
    auto engine = std::make_shared<FakeCallEngine>();
    GuestRoomCall guest(engine, [relay = members.relay] {
        return std::make_shared<FakeGuestRoomTransport>(relay);
    });
    guest.join(visited, GuestRoomCall::Role::guest, "Visitor");
    ASSERT_TRUE(eventually([&] { return members.alice.model->participants()->count() == 1; }));
    EXPECT_EQ(members.alice.row().data(GuestParticipantRows::Name).toString(), "Visitor");
    EXPECT_FALSE(members.alice.row().data(GuestParticipantRows::IsHost).toBool());
    const QString device = members.alice.row().data(GuestParticipantRows::DeviceKey).toString();
    EXPECT_EQ(device.toStdString(), guest.state().deviceKey.value_or(""));

    members.alice.model->setSilenced(device, true);
    ASSERT_TRUE(eventually([&] {
        return members.alice.row().data(GuestParticipantRows::IsSilenced).toBool() &&
               guest.state().isSilenced;
    }));
    members.alice.model->setSilenced(device, false);
    ASSERT_TRUE(eventually([&] {
        return !members.alice.row().data(GuestParticipantRows::IsSilenced).toBool() &&
               !guest.state().isSilenced;
    }));

    {
        // Before the thread pool has run any of it.
        test::HeldPool pool;
        const auto isSilenced = [&] {
            return members.alice.row().data(GuestParticipantRows::IsSilenced).toBool();
        };
        members.alice.model->setSilenced(device, true);
        EXPECT_TRUE(eventually(isSilenced));
        members.alice.model->setSilenced(device, false);
        EXPECT_TRUE(eventually([&] { return !isSilenced(); }));
        members.alice.model->setSilenced(device, true);
        members.alice.model->setMuted(true);
        EXPECT_TRUE(eventually([&] { return members.alice.model->isMuted(); }));
        members.alice.model->setMuted(false);
        EXPECT_TRUE(eventually([&] { return !members.alice.model->isMuted(); }));
    }
    EXPECT_TRUE(eventually([&] { return guest.state().isSilenced; }));
    QThreadPool::globalInstance()->waitForDone();
    EXPECT_FALSE(members.alice.engine->isMuted());

    members.alice.model->remove(device);
    ASSERT_TRUE(eventually([&] { return members.alice.model->participants()->count() == 0; }));
    EXPECT_TRUE(eventually([&] {
        return guest.state().ending == std::optional(GuestRoomCall::Ending::removed);
    }));
    EXPECT_EQ(members.alice.model->error(), KannuEnums::ErrorCode::None);
}

TEST(GuestRoomsModel, aRoomNoRelayTakesSaysSoAndIsNotMade) {
    Group members;
    members.relay->setRefuses(true);
    members.alice.model->make(group);
    ASSERT_TRUE(eventually([&] {
        return members.alice.model->error() == KannuEnums::ErrorCode::GuestRelaysUnreachable;
    }));
    EXPECT_EQ(members.alice.model->joinedGroupId(), "");
    EXPECT_TRUE(members.alice.model->links().isEmpty());
    EXPECT_TRUE(members.alice.service->sentEvents().empty());
}

TEST(GuestRoomsModel, aRoomLeftBeforeItWasMadeIsNotMade) {
    Group members;
    {
        test::HeldPool pool;
        members.alice.model->make(group);
        EXPECT_TRUE(eventually([&] { return members.alice.model->isWorking(); }));
        members.alice.model->leave();
        EXPECT_TRUE(eventually([&] { return !members.alice.model->isWorking(); }));
    }
    QThreadPool::globalInstance()->waitForDone();
    EXPECT_EQ(members.alice.engine->startCount(), 0);
    EXPECT_TRUE(members.alice.service->sentEvents().empty());
    EXPECT_EQ(members.alice.model->error(), KannuEnums::ErrorCode::None);
}

TEST(GuestRoomsModel, aMemberKnowsWhetherLeavingEndsTheRoom) {
    Group members;
    auto& alice = *members.alice.model;
    auto& bob = *members.bob.model;
    EXPECT_FALSE(alice.leavingEndsRoom());
    alice.make(group);
    ASSERT_TRUE(eventually([&] { return alice.leavingEndsRoom(); }));
    EXPECT_EQ(alice.joinedGroupId(), group);
    ASSERT_TRUE(eventually([&] { return !bob.links().isEmpty(); }));

    // Bob joins while Alice is asked about the leave, which then ends nothing.
    bool isAsked = true;
    QObject::connect(&alice, &GuestRoomsModel::leavingEndsRoomChanged,
                     [&] { isAsked = isAsked && alice.leavingEndsRoom(); });
    bob.join(group);
    ASSERT_TRUE(eventually([&] { return !isAsked && bob.joinedGroupId() == group; }));
    EXPECT_FALSE(alice.leavingEndsRoom());
    EXPECT_FALSE(bob.leavingEndsRoom());
    alice.leave();
    ASSERT_TRUE(eventually([&] { return bob.leavingEndsRoom(); }));
    EXPECT_FALSE(alice.leavingEndsRoom());
    EXPECT_EQ(bob.joinedGroupId(), group);
    ASSERT_EQ(members.alice.service->sentEvents().size(), 1u);

    // A device taken out of the group only leaves.
    members.bob.service->pushEvent(GroupEvent{"bob", group, GroupLeft{}});
    EXPECT_TRUE(eventually([&] { return !bob.leavingEndsRoom(); }));
    EXPECT_TRUE(members.bob.service->sentEvents().empty());

    // Not before the group's room is this device's.
    alice.rooms()->room()->join(GuestRoom::make(), GuestRoomCall::Role::host, "Alice", nullptr,
                                true);
    EXPECT_TRUE(alice.rooms()->room()->state().leavingEndsRoom);
    alice.setMuted(true);
    ASSERT_TRUE(eventually([&] { return alice.isMuted(); }));
    EXPECT_FALSE(alice.leavingEndsRoom());
}

TEST(GuestRoomsModel, aRoomOnItsWayIsGivenUpWhenTheModelGoes) {
    Group members;
    members.relay->setHolds(true);
    members.alice.model->make(group);
    EXPECT_TRUE(eventually([&] { return members.relay->waitingCount() == 1; }));
    members.alice.model.reset();
    // The leave waits beside the join, so no relay has taken the room yet.
    EXPECT_TRUE(eventually([&] { return members.relay->waitingCount() == 2; }));
    members.relay->setHolds(false);
    QThreadPool::globalInstance()->waitForDone();
    EXPECT_TRUE(members.alice.service->sentEvents().empty());
    EXPECT_EQ(members.alice.engine->startCount(), 1);
    EXPECT_EQ(members.alice.engine->stopCount(), 1);
}

TEST(SessionModel, makesGuestRoomsOnlyWithTheirFactoryAndAnEngine) {
    auto service = std::make_shared<FakeChatService>();
    service->setAccounts({testAccount("alice")});
    auto relay = std::make_shared<FakeGuestRelay>();
    auto engine = [] { return std::make_shared<FakeCallEngine>(); };
    std::shared_ptr<VoiceRoom> voiceOfRooms;
    auto rooms = [&](const Account& account, std::shared_ptr<ChatService> chats,
                     std::shared_ptr<VoiceRoom> voice) {
        voiceOfRooms = voice;
        auto call = std::make_shared<GuestRoomCall>(
            std::make_shared<FakeCallEngine>(),
            [relay] { return std::make_shared<FakeGuestRoomTransport>(relay); });
        return std::make_shared<GuestRooms>(account, std::move(chats), std::move(call),
                                            std::move(voice));
    };
    const auto ready = [](SessionModel& session) {
        session.load();
        return eventually([&] { return session.phase() == KannuEnums::Phase::Ready; });
    };

    SessionModel withBoth([service] { return service; }, 5ms, engine, rooms);
    EXPECT_EQ(withBoth.guestRooms(), nullptr);
    ASSERT_TRUE(ready(withBoth));
    ASSERT_NE(withBoth.guestRooms(), nullptr);
    EXPECT_EQ(withBoth.guestRooms()->parent(), &withBoth);
    EXPECT_EQ(voiceOfRooms, withBoth.voiceRoom()->room());

    SessionModel withoutFactory([service] { return service; }, 5ms, engine);
    ASSERT_TRUE(ready(withoutFactory));
    EXPECT_EQ(withoutFactory.guestRooms(), nullptr);

    SessionModel withoutEngine([service] { return service; }, 5ms, {}, rooms);
    ASSERT_TRUE(ready(withoutEngine));
    EXPECT_EQ(withoutEngine.guestRooms(), nullptr);
}

}  // namespace
}  // namespace kannu::models
