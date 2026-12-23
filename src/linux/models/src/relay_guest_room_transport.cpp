#include "kannu/models/relay_guest_room_transport.h"

#include <QMetaObject>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QWebSocket>

#include <cstdint>
#include <ctime>
#include <future>
#include <map>
#include <optional>
#include <set>

#include "kannu/models.h"

namespace kannu::models {

namespace {

// Qt's own is 2 GB.
constexpr quint64 maxMessageSize = 1 << 20;

}  // namespace

class RelayGuestRoomTransport::Worker final : public QObject {
public:
    using Taken = std::shared_ptr<std::promise<bool>>;

    Worker(std::vector<std::string> relays, Timing timing)
        : relays_(std::move(relays)), timing_(timing), connections_(relays_.size()),
          ping_(new QTimer(this)) {
        ping_->setInterval(timing_.pingInterval);
        connect(ping_, &QTimer::timeout, this, [this] { ping(); });
    }

    void setLog(std::function<void(const std::string&)> log) { log_ = std::move(log); }

    void open(const std::string& roomId, std::function<void(const GuestRoomEvent&)> onEvent) {
        close();
        roomId_ = roomId;
        onEvent_ = std::move(onEvent);
        for (std::size_t relay = 0; relay < relays_.size(); ++relay) connectTo(relay);
        ping_->start();
    }

    void post(const GuestRoomEvent& event, Taken taken) {
        if (!roomId_ || relays_.empty()) {
            taken->set_value(false);
            return;
        }
        auto& pending = pending_[event.id];
        pending.frame = QString::fromStdString(event.frame());
        pending.waiting.push_back(std::move(taken));
        for (auto& connection : connections_)
            if (connection.isUsable) connection.socket->sendTextMessage(pending.frame);
        QTimer::singleShot(timing_.takeTimeout, this,
                           [this, id = event.id, stay = stay_] {
                               if (stay == stay_) settle(id, false);
                           });
    }

    void close() {
        ++stay_;
        ping_->stop();
        roomId_.reset();
        onEvent_ = nullptr;
        filter_ = GuestEventFilter();
        for (auto& connection : connections_) cancel(connection);
        while (!pending_.empty()) settle(pending_.begin()->first, false);
    }

private:
    struct Connection {
        QWebSocket* socket = nullptr;
        // Whether the room's events were asked for on this socket.
        bool isUsable = false;
        bool awaitsPong = false;
    };

    struct Pending {
        QString frame;
        std::set<std::size_t> refusedBy;
        std::vector<Taken> waiting;
    };

    void connectTo(std::size_t relay) {
        auto* socket = new QWebSocket(QString(), QWebSocketProtocol::VersionLatest, this);
        connections_[relay] = {socket, false, false};
        socket->setMaxAllowedIncomingFrameSize(maxMessageSize);
        socket->setMaxAllowedIncomingMessageSize(maxMessageSize);
        connect(socket, &QWebSocket::connected, this, [this, relay, socket] {
            if (connections_[relay].socket == socket) ask(relay);
        });
        connect(socket, &QWebSocket::textMessageReceived, this,
                [this, relay, socket](const QString& text) {
                    if (connections_[relay].socket == socket) take(relay, text.toStdString());
                });
        connect(socket, &QWebSocket::pong, this, [this, relay, socket] {
            if (connections_[relay].socket == socket) connections_[relay].awaitsPong = false;
        });
        connect(socket, &QWebSocket::disconnected, this,
                [this, relay, socket] { drop(relay, socket); });
        connect(socket, &QWebSocket::errorOccurred, this,
                [this, relay, socket] { drop(relay, socket); });
        socket->open(QUrl(QString::fromStdString(relays_[relay])));
    }

    void ask(std::size_t relay) {
        auto& connection = connections_[relay];
        connection.socket->sendTextMessage(QString::fromStdString(
            GuestRelayMessage::request(*roomId_, std::int64_t(std::time(nullptr)))));
        connection.isUsable = true;
        for (const auto& [id, pending] : pending_)
            connection.socket->sendTextMessage(pending.frame);
    }

    void take(std::size_t relay, const std::string& text) {
        auto message = GuestRelayMessage::parse(text);
        switch (message.type) {
        case GuestRelayMessage::Type::event:
            if (message.event && filter_.takes(*message.event, *roomId_) && onEvent_)
                onEvent_(*message.event);
            break;
        case GuestRelayMessage::Type::ok:
            if (message.took) {
                settle(message.id, true);
            } else {
                note(relays_[relay] + " refused " + message.id.substr(0, 8) + ": " +
                     message.reason);
                refuse(message.id, relay);
            }
            break;
        case GuestRelayMessage::Type::closed:
            drop(relay, connections_[relay].socket);
            break;
        case GuestRelayMessage::Type::other:
            break;
        }
    }

    void drop(std::size_t relay, QWebSocket* socket) {
        auto& connection = connections_[relay];
        if (!socket || connection.socket != socket) return;
        note(relays_[relay] + " dropped: " + socket->errorString().toStdString());
        cancel(connection);
        std::vector<std::string> ids;
        for (const auto& [id, pending] : pending_) ids.push_back(id);
        for (const auto& id : ids) refuse(id, relay);
        if (!roomId_) return;
        QTimer::singleShot(timing_.retryDelay, this, [this, relay, stay = stay_] {
            if (stay == stay_ && !connections_[relay].socket) connectTo(relay);
        });
    }

    void cancel(Connection& connection) {
        if (!connection.socket) return;
        QWebSocket* socket = connection.socket;
        connection = {};
        socket->disconnect(this);
        socket->abort();
        socket->deleteLater();
    }

    void ping() {
        for (std::size_t relay = 0; relay < connections_.size(); ++relay) {
            auto& connection = connections_[relay];
            if (!connection.isUsable) continue;
            if (connection.awaitsPong) {
                drop(relay, connection.socket);
                continue;
            }
            connection.awaitsPong = true;
            connection.socket->ping();
        }
    }

    void refuse(const std::string& id, std::size_t relay) {
        auto pending = pending_.find(id);
        if (pending == pending_.end()) return;
        pending->second.refusedBy.insert(relay);
        if (pending->second.refusedBy.size() >= relays_.size()) settle(id, false);
    }

    void settle(const std::string& id, bool taken) {
        auto pending = pending_.find(id);
        if (pending == pending_.end()) return;
        note("event " + id.substr(0, 8) + ", " + std::to_string(pending->second.frame.size()) +
             " bytes, taken: " + (taken ? "yes" : "no"));
        for (auto& waiting : pending->second.waiting) waiting->set_value(taken);
        pending_.erase(pending);
    }

    void note(const std::string& line) {
        if (log_) log_("guest relays: " + line);
    }

    const std::vector<std::string> relays_;
    const Timing timing_;
    std::vector<Connection> connections_;
    QTimer* ping_;
    std::function<void(const std::string&)> log_;
    // Counts the times the room was opened or closed, so a timer of an earlier stay does nothing.
    std::uint64_t stay_ = 0;
    std::optional<std::string> roomId_;
    std::function<void(const GuestRoomEvent&)> onEvent_;
    GuestEventFilter filter_;
    std::map<std::string, Pending> pending_;
};

RelayGuestRoomTransport::RelayGuestRoomTransport(std::vector<std::string> relays, Timing timing)
    : thread_(std::make_unique<QThread>()), worker_(new Worker(std::move(relays), timing)) {
    thread_->setObjectName("guest relays");
    worker_->moveToThread(thread_.get());
    QObject::connect(thread_.get(), &QThread::finished, worker_, &QObject::deleteLater);
    thread_->start();
}

RelayGuestRoomTransport::~RelayGuestRoomTransport() {
    close();
    thread_->quit();
    thread_->wait();
}

void RelayGuestRoomTransport::setLog(std::function<void(const std::string&)> log) {
    onWorker([this, log = std::move(log)]() mutable { worker_->setLog(std::move(log)); });
}

void RelayGuestRoomTransport::open(const std::string& roomId,
                                   std::function<void(const GuestRoomEvent&)> onEvent) {
    onWorker([this, roomId, onEvent = std::move(onEvent)]() mutable {
        worker_->open(roomId, std::move(onEvent));
    });
}

void RelayGuestRoomTransport::send(const GuestRoomEvent& event) {
    auto taken = std::make_shared<std::promise<bool>>();
    auto answer = taken->get_future();
    QMetaObject::invokeMethod(
        worker_, [worker = worker_, event, taken] { worker->post(event, taken); },
        Qt::QueuedConnection);
    if (!answer.get())
        throw Error(Error::Code::guestRelaysUnreachable, "no relay took the guest room's event");
}

void RelayGuestRoomTransport::close() {
    onWorker([this] { worker_->close(); });
}

void RelayGuestRoomTransport::onWorker(std::function<void()> body) {
    if (QThread::currentThread() == thread_.get())
        body();
    else
        QMetaObject::invokeMethod(worker_, std::move(body), Qt::BlockingQueuedConnection);
}

}  // namespace kannu::models
