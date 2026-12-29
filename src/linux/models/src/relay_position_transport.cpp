#include "kannu/models/relay_position_transport.h"

#include <QMetaObject>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QWebSocket>

#include <algorithm>
#include <future>
#include <map>
#include <set>

#include "kannu/guest_signal.h"
#include "kannu/models.h"

namespace kannu::models {

namespace {

// Qt's own is 2 GB, and a position's event has less than 1 KB.
constexpr quint64 maxMessageSize = 1 << 16;

// A relay that has the event or a later one of the same key.
bool hasIt(const std::string& refusal) {
    return refusal.starts_with("duplicate:") || refusal.starts_with("replaced:");
}

// The word before a refusal's colon. What follows can repeat the event.
std::string prefix(const std::string& refusal) {
    const auto colon = refusal.find(':');
    const std::string word = refusal.substr(0, colon);
    const bool isWord = colon != std::string::npos && word.size() <= 20 &&
                        std::all_of(word.begin(), word.end(), [](char letter) {
                            return (letter >= 'a' && letter <= 'z') || letter == '-';
                        });
    return isWord ? word : "no reason";
}

}  // namespace

class RelayPositionTransport::Worker final : public QObject {
public:
    using Taken = std::shared_ptr<std::promise<bool>>;

    Worker(std::vector<std::string> relays, Timing timing)
        : relays_(std::move(relays)), timing_(timing), connections_(relays_.size()),
          ping_(new QTimer(this)) {
        ping_->setInterval(timing_.pingInterval);
        connect(ping_, &QTimer::timeout, this, [this] { ping(); });
    }

    void setLog(std::function<void(const std::string&)> log) { log_ = std::move(log); }

    void post(const PositionEvent& event, Reach reach, Taken taken) {
        if (isClosed_ || relays_.empty()) {
            taken->set_value(false);
            return;
        }
        const auto number = next_++;
        auto& pending = pending_[number];
        pending = {event.id, QString::fromStdString(event.frame()), reach, {}, {},
                   std::move(taken)};
        for (auto& connection : connections_)
            if (connection.isUsable) connection.socket->sendTextMessage(pending.frame);
        QTimer::singleShot(timing_.sendLimit, this, [this, number] { settle(number, false); });
        connectWhereNeeded();
    }

    void subscribe(const std::vector<std::string>& authors,
                   std::function<void(const PositionEvent&)> onEvent) {
        if (isClosed_) return;
        const bool wasAsked = !authors_.empty();
        authors_ = authors;
        onEvent_ = authors.empty() ? nullptr : std::move(onEvent);
        for (auto& connection : connections_)
            if (connection.isUsable && (wasAsked || !authors_.empty()))
                connection.socket->sendTextMessage(question());
        connectWhereNeeded();
        dropIfIdle();
    }

    void close() {
        isClosed_ = true;
        authors_.clear();
        onEvent_ = nullptr;
        while (!pending_.empty()) settle(pending_.begin()->first, false);
        dropIfIdle();
    }

private:
    struct Connection {
        QWebSocket* socket = nullptr;
        // Whether it is open.
        bool isUsable = false;
        bool awaitsPong = false;
        // Whether a new one waits for its time.
        bool isDelayed = false;
        // Connections in a row that brought nothing.
        int failures = 0;
    };

    struct Pending {
        std::string id;
        QString frame;
        Reach reach = Reach::one;
        std::set<std::size_t> takenBy;
        std::set<std::size_t> refusedBy;
        Taken taken;
    };

    bool isNeeded() const { return !authors_.empty() || !pending_.empty(); }

    // Asks for the authors in place of those asked for before, or for nothing any more.
    QString question() const {
        return authors_.empty() ? QStringLiteral(R"(["CLOSE","kannu"])")
                                : QString::fromStdString(PositionEvent::request(authors_));
    }

    void connectWhereNeeded() {
        if (!isNeeded()) return;
        for (std::size_t relay = 0; relay < relays_.size(); ++relay)
            if (!connections_[relay].socket && !connections_[relay].isDelayed) connectTo(relay);
        if (!ping_->isActive()) ping_->start();
    }

    void dropIfIdle() {
        if (isNeeded()) return;
        ping_->stop();
        for (auto& connection : connections_) cancel(connection);
    }

    void connectTo(std::size_t relay) {
        auto* socket = new QWebSocket(QString(), QWebSocketProtocol::VersionLatest, this);
        connections_[relay].socket = socket;
        socket->setMaxAllowedIncomingFrameSize(maxMessageSize);
        socket->setMaxAllowedIncomingMessageSize(maxMessageSize);
        connect(socket, &QWebSocket::connected, this, [this, relay, socket] {
            if (connections_[relay].socket == socket) begin(relay);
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

    void begin(std::size_t relay) {
        auto& connection = connections_[relay];
        connection.isUsable = true;
        if (!authors_.empty()) connection.socket->sendTextMessage(question());
        for (const auto& [number, pending] : pending_)
            if (!pending.takenBy.contains(relay) && !pending.refusedBy.contains(relay))
                connection.socket->sendTextMessage(pending.frame);
    }

    void take(std::size_t relay, const std::string& text) {
        const auto message = GuestRelayMessage::parse(text);
        switch (message.type) {
        case GuestRelayMessage::Type::event:
            connections_[relay].failures = 0;
            if (message.event && onEvent_) onEvent_(PositionEvent::of(*message.event));
            break;
        case GuestRelayMessage::Type::ok:
            connections_[relay].failures = 0;
            answer(relay, message);
            break;
        case GuestRelayMessage::Type::closed:
            // Also what a relay may say to the end of a question.
            if (!authors_.empty()) {
                note(relays_[relay] + " ended the question");
                drop(relay, connections_[relay].socket);
            }
            break;
        case GuestRelayMessage::Type::other:
            if (text.starts_with("[\"EOSE\"")) connections_[relay].failures = 0;
            break;
        }
    }

    void answer(std::size_t relay, const GuestRelayMessage& message) {
        const bool isTaken = message.took || hasIt(message.reason);
        if (!isTaken) note(relays_[relay] + " refused an event: " + prefix(message.reason));
        std::vector<std::uint64_t> settled;
        for (auto& [number, pending] : pending_) {
            if (pending.id != message.id) continue;
            (isTaken ? pending.takenBy : pending.refusedBy).insert(relay);
            const std::size_t wanted = pending.reach == Reach::all ? relays_.size() : 1;
            if (pending.takenBy.size() >= wanted ||
                pending.refusedBy.size() > relays_.size() - wanted)
                settled.push_back(number);
        }
        for (const auto number : settled) {
            const auto& pending = pending_.at(number);
            settle(number, pending.reach == Reach::all ? pending.refusedBy.empty()
                                                       : !pending.takenBy.empty());
        }
    }

    void drop(std::size_t relay, QWebSocket* socket) {
        auto& connection = connections_[relay];
        if (!socket || connection.socket != socket) return;
        note(relays_[relay] + " dropped: " + socket->errorString().toStdString());
        const auto delay = std::min<std::chrono::milliseconds>(
            timing_.retryDelay * (1 << std::min(connection.failures++, 10)),
            timing_.longestRetryDelay);
        cancel(connection);
        connection.isDelayed = true;
        // An event that waits goes again over the next connection while its time lasts.
        QTimer::singleShot(delay, this, [this, relay] {
            connections_[relay].isDelayed = false;
            connectWhereNeeded();
        });
    }

    void cancel(Connection& connection) {
        if (!connection.socket) return;
        QWebSocket* socket = std::exchange(connection.socket, nullptr);
        connection.isUsable = false;
        connection.awaitsPong = false;
        socket->disconnect(this);
        socket->close();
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

    void settle(std::uint64_t number, bool isTaken) {
        const auto found = pending_.find(number);
        if (found == pending_.end()) return;
        note(std::string("an event was taken: ") + (isTaken ? "yes" : "no"));
        found->second.taken->set_value(isTaken);
        pending_.erase(found);
        dropIfIdle();
    }

    void note(const std::string& line) {
        if (log_) log_("position relays: " + line);
    }

    const std::vector<std::string> relays_;
    const Timing timing_;
    std::vector<Connection> connections_;
    QTimer* ping_;
    std::function<void(const std::string&)> log_;
    bool isClosed_ = false;
    std::vector<std::string> authors_;
    std::function<void(const PositionEvent&)> onEvent_;
    std::uint64_t next_ = 0;
    std::map<std::uint64_t, Pending> pending_;
};

RelayPositionTransport::RelayPositionTransport(std::vector<std::string> relays, Timing timing)
    : thread_(std::make_unique<QThread>()), worker_(new Worker(std::move(relays), timing)) {
    thread_->setObjectName("position relays");
    worker_->moveToThread(thread_.get());
    QObject::connect(thread_.get(), &QThread::finished, worker_, &QObject::deleteLater);
    thread_->start();
}

RelayPositionTransport::~RelayPositionTransport() {
    close();
    thread_->quit();
    thread_->wait();
}

void RelayPositionTransport::setLog(std::function<void(const std::string&)> log) {
    onWorker([this, log = std::move(log)]() mutable { worker_->setLog(std::move(log)); });
}

void RelayPositionTransport::send(const PositionEvent& event, Reach reach) {
    auto taken = std::make_shared<std::promise<bool>>();
    auto answer = taken->get_future();
    QMetaObject::invokeMethod(
        worker_, [worker = worker_, event, reach, taken] { worker->post(event, reach, taken); },
        Qt::QueuedConnection);
    if (!answer.get())
        throw Error(Error::Code::other, reach == Reach::all ? "not every relay took the position"
                                                            : "no relay took the position");
}

void RelayPositionTransport::subscribe(const std::vector<std::string>& authors,
                                       std::function<void(const PositionEvent&)> onEvent) {
    onWorker([this, &authors, onEvent = std::move(onEvent)]() mutable {
        worker_->subscribe(authors, std::move(onEvent));
    });
}

void RelayPositionTransport::close() {
    onWorker([this] { worker_->close(); });
}

void RelayPositionTransport::onWorker(std::function<void()> body) {
    if (QThread::currentThread() == thread_.get())
        body();
    else
        QMetaObject::invokeMethod(worker_, std::move(body), Qt::BlockingQueuedConnection);
}

}  // namespace kannu::models
