#include <gtest/gtest.h>

#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QThread>
#include <QWebSocket>
#include <QWebSocketServer>

#include <chrono>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "eventually.h"
#include "kannu/guest_room.h"
#include "kannu/models.h"
#include "kannu/models/relay_position_transport.h"

namespace kannu::models {
namespace {

using namespace std::chrono_literals;
using test::eventually;
using Reach = PositionTransport::Reach;

constexpr std::int64_t createdAt = 1'766'500'000;
const std::string key(64, 'a');

// A relay on 127.0.0.1, on a thread of its own, which keeps the newest event of each key.
class PositionRelay {
public:
    PositionRelay() : host_(new Host) {
        host_->moveToThread(&thread_);
        QObject::connect(&thread_, &QThread::finished, host_, &QObject::deleteLater);
        thread_.start();
        onHost([this] { host_->listen(0); });
        onHost([this] { port_ = host_->server->serverPort(); });
    }
    ~PositionRelay() {
        stop();
        thread_.quit();
        thread_.wait();
    }

    std::string url() const { return "ws://127.0.0.1:" + std::to_string(port_); }
    void stop() {
        onHost([this] {
            host_->server->close();
            host_->dropAll();
        });
    }
    void startAgain() {
        onHost([this] { host_->listen(port_); });
    }
    void dropAll() {
        onHost([this] { host_->dropAll(); });
    }
    // How it answers an event: it takes it for an empty reason, refuses it for another, and without
    // one says nothing.
    void answer(std::optional<QString> reason) {
        onHost([&] { host_->reason = reason; });
    }
    void say(const QString& text) {
        onHost([&] {
            for (QWebSocket* socket : host_->sockets) socket->sendTextMessage(text);
        });
    }
    // Reads nothing more from its connections, which stay open.
    void freeze() {
        QMetaObject::invokeMethod(
            host_, [released = released_.get_future().share()] { released.wait(); },
            Qt::QueuedConnection);
    }
    void release() { released_.set_value(); }

    int open() {
        int count = 0;
        onHost([&] { count = int(host_->sockets.size()); });
        return count;
    }
    int connections() {
        int count = 0;
        onHost([&] { count = host_->accepted; });
        return count;
    }
    // The authors that each open connection asks for.
    std::vector<QStringList> asked() {
        std::vector<QStringList> asked;
        onHost([&] {
            for (const auto& [socket, authors] : host_->asked) asked.push_back(authors);
        });
        return asked;
    }
    std::vector<std::string> taken() {
        std::vector<std::string> ids;
        onHost([&] { ids = host_->taken; });
        return ids;
    }

private:
    struct Host : QObject {
        QWebSocketServer* server = nullptr;
        std::vector<QWebSocket*> sockets;
        std::map<QWebSocket*, QStringList> asked;
        std::map<QString, QJsonObject> newest;
        std::vector<std::string> taken;
        std::optional<QString> reason = QString();
        int accepted = 0;

        void listen(quint16 port) {
            delete server;
            server = new QWebSocketServer("position relay", QWebSocketServer::NonSecureMode, this);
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
            server->listen(QHostAddress::LocalHost, port);
        }

        static void send(QWebSocket* socket, const QJsonArray& message) {
            socket->sendTextMessage(
                QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact)));
        }

        void take(QWebSocket* socket, const QString& text) {
            const QJsonArray message = QJsonDocument::fromJson(text.toUtf8()).array();
            const QString type = message.at(0).toString();
            if (type == "REQ") {
                QStringList authors;
                for (const auto& author : message.at(2).toObject().value("authors").toArray())
                    authors.append(author.toString());
                asked[socket] = authors;
                for (const auto& author : authors)
                    if (newest.contains(author)) send(socket, {"EVENT", message.at(1), newest[author]});
                send(socket, {"EOSE", message.at(1)});
            } else if (type == "CLOSE") {
                asked.erase(socket);
            } else if (type == "EVENT") {
                const QJsonObject event = message.at(1).toObject();
                if (!reason) return;
                send(socket, {"OK", event.value("id"), reason->isEmpty(), *reason});
                if (!reason->isEmpty()) return;
                taken.push_back(event.value("id").toString().toStdString());
                const QString author = event.value("pubkey").toString();
                newest[author] = event;
                for (const auto& [other, authors] : asked)
                    if (authors.contains(author)) send(other, {"EVENT", "kannu", event});
            }
        }

        void forget(QWebSocket* socket) {
            asked.erase(socket);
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
    };

    void onHost(const std::function<void()>& body) {
        QMetaObject::invokeMethod(host_, body, Qt::BlockingQueuedConnection);
    }

    QThread thread_;
    Host* host_;
    quint16 port_ = 0;
    std::promise<void> released_;
};

// The ids of the events a transport handed on, in order.
class Heard {
public:
    std::function<void(const PositionEvent&)> feed() {
        return [this](const PositionEvent& event) {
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

struct Lines {
    std::function<void(const std::string&)> log() {
        return [this](const std::string& line) {
            std::lock_guard lock(mutex);
            text += line + "\n";
        };
    }
    std::string all() {
        std::lock_guard lock(mutex);
        return text;
    }

    std::mutex mutex;
    std::string text;
};

const RelayPositionTiming fast{.sendLimit = 2000ms,
                               .retryDelay = 20ms,
                               .longestRetryDelay = 100ms,
                               .pingInterval = 100ms};

PositionEvent event(const GuestKey& author, std::int64_t at = createdAt) {
    return PositionEvent::make(Position{60.17, 24.94, 20, at}, author, key, at).value();
}

const GuestKey author = GuestKey::make();

TEST(RelayPositionTransport, handsAnEventToEveryRelayAndOpensNothingWithoutNeed) {
    PositionRelay first;
    PositionRelay second;
    RelayPositionTransport transport({first.url(), second.url()}, fast);
    QThread::msleep(100);
    EXPECT_EQ(first.connections(), 0);
    const PositionEvent sent = event(author);
    transport.send(sent, Reach::all);
    EXPECT_EQ(first.taken(), std::vector{sent.id});
    EXPECT_EQ(second.taken(), std::vector{sent.id});
    EXPECT_TRUE(eventually([&] { return first.open() == 0 && second.open() == 0; }));
}

TEST(RelayPositionTransport, oneRelayIsEnoughForAPositionAndNotForAnEnd) {
    PositionRelay first;
    PositionRelay second;
    second.stop();
    RelayPositionTransport transport({first.url(), second.url()}, {.sendLimit = 400ms,
                                                                   .retryDelay = 20ms});
    EXPECT_NO_THROW(transport.send(event(author), Reach::one));
    EXPECT_THROW(transport.send(event(author), Reach::all), Error);
}

TEST(RelayPositionTransport, anEventWaitsForARelayThatComesBackInTime) {
    PositionRelay relay;
    relay.stop();
    RelayPositionTransport transport({relay.url()}, fast);
    auto sent = std::async(std::launch::async, [&] { transport.send(event(author), Reach::all); });
    QThread::msleep(150);
    relay.startAgain();
    EXPECT_NO_THROW(sent.get());
}

TEST(RelayPositionTransport, aRefusalFailsAtOnce) {
    PositionRelay relay;
    relay.answer("blocked: not here");
    RelayPositionTransport transport({relay.url()}, {.sendLimit = 60s});
    EXPECT_THROW(transport.send(event(author), Reach::one), Error);
}

TEST(RelayPositionTransport, aRelayThatHasTheEventOrALaterOneTookIt) {
    PositionRelay relay;
    RelayPositionTransport transport({relay.url()}, fast);
    for (const char* reason : {"duplicate: have it", "replaced: have a newer one"}) {
        relay.answer(reason);
        EXPECT_NO_THROW(transport.send(event(author), Reach::all)) << reason;
    }
}

TEST(RelayPositionTransport, aSilentRelayFailsTheEventWhenItsTimeIsUp) {
    PositionRelay relay;
    relay.answer({});
    RelayPositionTransport transport({relay.url()}, {.sendLimit = 200ms});
    EXPECT_THROW(transport.send(event(author), Reach::one), Error);
}

TEST(RelayPositionTransport, hearsTheNewestOfEachAuthorAndTheNextOnes) {
    const GuestKey other = GuestKey::make();
    PositionRelay relay;
    RelayPositionTransport sender({relay.url()}, fast);
    const PositionEvent first = event(author);
    const PositionEvent next = event(author, createdAt + 60);
    sender.send(first, Reach::one);
    sender.send(event(other), Reach::one);
    RelayPositionTransport transport({relay.url()}, fast);
    Heard heard;
    transport.subscribe({author.publicKey()}, heard.feed());
    EXPECT_TRUE(eventually([&] { return heard.ids().size() == 1; }));
    sender.send(next, Reach::one);
    sender.send(event(other, createdAt + 60), Reach::one);
    EXPECT_TRUE(eventually([&] { return heard.ids().size() == 2; }));
    EXPECT_EQ(heard.ids(), (std::vector{first.id, next.id}));
    transport.subscribe({other.publicKey()}, heard.feed());
    EXPECT_TRUE(eventually([&] { return heard.ids().size() == 3; }));
    EXPECT_EQ(relay.asked(), std::vector{QStringList{QString::fromStdString(other.publicKey())}});
    EXPECT_EQ(relay.connections(), 1 + 2 + 2);
}

TEST(RelayPositionTransport, askingForNobodyEndsTheConnection) {
    PositionRelay relay;
    RelayPositionTransport transport({relay.url()}, fast);
    transport.subscribe({author.publicKey()}, [](const PositionEvent&) {});
    EXPECT_TRUE(eventually([&] { return relay.asked().size() == 1; }));
    transport.subscribe({}, {});
    EXPECT_TRUE(eventually([&] { return relay.open() == 0; }));
    QThread::msleep(150);
    EXPECT_EQ(relay.connections(), 1);
}

TEST(RelayPositionTransport, asksAgainAfterADropAndAfterAnEndedQuestion) {
    PositionRelay relay;
    RelayPositionTransport transport({relay.url()}, fast);
    transport.subscribe({author.publicKey()}, [](const PositionEvent&) {});
    EXPECT_TRUE(eventually([&] { return relay.asked().size() == 1; }));
    relay.dropAll();
    EXPECT_TRUE(eventually([&] { return relay.connections() == 2 && relay.asked().size() == 1; }));
    relay.say(R"(["CLOSED","kannu","error: shutting down"])");
    EXPECT_TRUE(eventually([&] { return relay.connections() == 3 && relay.asked().size() == 1; }));
}

TEST(RelayPositionTransport, leavesAConnectionThatIsOpenAndSilent) {
    PositionRelay silent;
    RelayPositionTransport transport({silent.url()}, fast);
    Lines lines;
    transport.setLog(lines.log());
    transport.subscribe({author.publicKey()}, [](const PositionEvent&) {});
    EXPECT_TRUE(eventually([&] { return silent.asked().size() == 1; }));
    QThread::msleep(300);
    EXPECT_EQ(silent.connections(), 1);
    silent.freeze();
    EXPECT_TRUE(eventually([&] { return lines.all().find("dropped") != std::string::npos; }));
    silent.release();
    EXPECT_TRUE(
        eventually([&] { return silent.connections() > 1 && silent.asked().size() == 1; }));
}

TEST(RelayPositionTransport, passesOverWhatIsNoEvent) {
    PositionRelay relay;
    RelayPositionTransport transport({relay.url()}, fast);
    Heard heard;
    transport.subscribe({author.publicKey()}, heard.feed());
    EXPECT_TRUE(eventually([&] { return relay.asked().size() == 1; }));
    for (const char* text : {"", "[]", "{", R"(["EVENT","kannu",{}])", R"(["NOTICE","hello"])"})
        relay.say(text);
    transport.send(event(author), Reach::one);
    EXPECT_TRUE(eventually([&] { return heard.ids().size() == 1; }));
    EXPECT_EQ(relay.connections(), 1);
}

TEST(RelayPositionTransport, closingFailsWhatWaitsAndWhatComesAfter) {
    PositionRelay relay;
    relay.answer({});
    RelayPositionTransport transport({relay.url()}, {.sendLimit = 60s});
    transport.subscribe({author.publicKey()}, [](const PositionEvent&) {});
    auto sent = std::async(std::launch::async, [&] { transport.send(event(author), Reach::one); });
    EXPECT_TRUE(eventually([&] { return relay.asked().size() == 1; }));
    transport.close();
    EXPECT_THROW(sent.get(), Error);
    EXPECT_THROW(transport.send(event(author), Reach::one), Error);
    transport.subscribe({author.publicKey()}, [](const PositionEvent&) {});
    EXPECT_TRUE(eventually([&] { return relay.open() == 0; }));
}

TEST(RelayPositionTransport, itsLogNamesNoEvent) {
    PositionRelay relay;
    RelayPositionTransport transport({relay.url()}, fast);
    Lines lines;
    transport.setLog(lines.log());
    const PositionEvent sent = event(author);
    transport.send(sent, Reach::one);
    relay.answer(QString::fromStdString("blocked: " + sent.id + " of " + sent.pubkey));
    EXPECT_THROW(transport.send(sent, Reach::one), Error);
    relay.answer(QString::fromStdString(sent.pubkey));
    EXPECT_THROW(transport.send(sent, Reach::one), Error);
    const std::string text = lines.all();
    EXPECT_NE(text.find("an event was taken: yes"), std::string::npos);
    EXPECT_NE(text.find("refused an event: blocked"), std::string::npos);
    EXPECT_NE(text.find("refused an event: no reason"), std::string::npos);
    EXPECT_EQ(text.find(sent.id), std::string::npos);
    EXPECT_EQ(text.find(sent.pubkey), std::string::npos);
}

}  // namespace
}  // namespace kannu::models
