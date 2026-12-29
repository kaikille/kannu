#include "kannu/win/relay_position_transport.h"

#include <algorithm>
#include <cstdint>
#include <future>
#include <map>
#include <optional>
#include <set>
#include <utility>

#include "kannu/guest_signal.h"
#include "kannu/models.h"
#include "loop.h"

namespace kannu::win {

namespace {

// A position's event has less than 1 KB.
constexpr std::size_t maxMessageSize = 1 << 16;

// A relay that has the event or a later one of the same key.
bool hasIt(const std::string& refusal) {
    return refusal.starts_with("duplicate:") || refusal.starts_with("replaced:");
}

// The word before a refusal's colon. What follows can repeat the event.
std::string prefix(const std::string& refusal) {
    const auto colon = refusal.find(':');
    const std::string word = refusal.substr(0, colon);
    const bool isWord = colon != std::string::npos && word.size() <= 20 &&
                        std::ranges::all_of(word, [](char letter) {
                            return (letter >= 'a' && letter <= 'z') || letter == '-';
                        });
    return isWord ? word : "no reason";
}

}  // namespace

// The transport's state, touched only on the loop's thread.
class RelayPositionTransport::Worker {
public:
    using Taken = std::shared_ptr<std::promise<bool>>;

    Worker(std::shared_ptr<Loop> loop, std::vector<std::string> relays,
           RelaySocketFactory makeSocket, Timing timing)
        : loop_(std::move(loop)), relays_(std::move(relays)), makeSocket_(std::move(makeSocket)),
          timing_(timing), connections_(relays_.size()) {}

    void setLog(std::function<void(const std::string&)> log) { log_ = std::move(log); }

    void post(const PositionEvent& event, Reach reach, Loop::Clock::time_point deadline,
              Taken taken) {
        if (isClosed_ || relays_.empty()) {
            taken->set_value(false);
            return;
        }
        const auto number = lastPending_++;
        auto& pending = pending_[number];
        pending = {event.id, event.frame(), reach, {}, {}, std::move(taken)};
        for (auto& connection : connections_)
            if (connection.isUsable) connection.socket->send(pending.frame);
        loop_->at(deadline, [this, number] { settle(number, false); });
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
                connection.socket->send(question());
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
        std::shared_ptr<RelaySocket> socket;
        // Tells this socket's events from those of the ones before it. 0 without a socket.
        std::uint64_t number = 0;
        // Whether it is open.
        bool isUsable = false;
        bool awaitsAnswer = false;
    };

    // What outlives a relay's connections.
    struct Retry {
        // Whether a new connection waits for its time.
        bool isDelayed = false;
        // Connections in a row that brought nothing.
        int failures = 0;
    };

    struct Pending {
        std::string id;
        std::string frame;
        Reach reach = Reach::one;
        std::set<std::size_t> takenBy;
        std::set<std::size_t> refusedBy;
        Taken taken;
    };

    bool isNeeded() const { return !authors_.empty() || !pending_.empty(); }

    // Asks for the authors in place of those asked for before, or for nothing any more.
    std::string question() const {
        return authors_.empty() ? R"(["CLOSE","kannu"])" : PositionEvent::request(authors_);
    }

    void connectWhereNeeded() {
        if (!isNeeded()) return;
        for (std::size_t relay = 0; relay < relays_.size(); ++relay)
            if (!connections_[relay].number && !retries_[relay].isDelayed) connectTo(relay);
        if (!std::exchange(isPinging_, true)) pingLater();
    }

    void dropIfIdle() {
        if (isNeeded()) return;
        for (auto& connection : connections_) cancel(connection);
    }

    void connectTo(std::size_t relay) {
        const std::uint64_t number = ++lastNumber_;
        connections_[relay] = {nullptr, number, false, false};
        // Runs body on the loop if this socket is still the relay's.
        const auto forward = [this, loop = std::weak_ptr(loop_), relay,
                              number](std::function<void()> body) {
            if (const auto running = loop.lock())
                running->post([this, relay, number, body = std::move(body)] {
                    if (connections_[relay].number == number) body();
                });
        };
        RelaySocket::Events events;
        events.onConnected = [this, relay, forward] { forward([this, relay] { begin(relay); }); };
        events.onText = [this, relay, number, forward](std::string text) {
            forward([this, relay, number, text = std::move(text)] {
                connections_[relay].awaitsAnswer = false;
                if (text.size() > maxMessageSize) return drop(relay, "it sent too much at once");
                take(relay, text);
                if (connections_[relay].number == number) connections_[relay].socket->next();
            });
        };
        events.onClosed = [this, relay, forward](std::string reason) {
            forward([this, relay, reason = std::move(reason)] { drop(relay, reason); });
        };
        connections_[relay].socket = makeSocket_(relays_[relay], std::move(events));
        loop_->after(timing_.openTimeout, [this, relay, number] {
            if (connections_[relay].number == number && !connections_[relay].isUsable)
                drop(relay, "it did not answer in time");
        });
    }

    void begin(std::size_t relay) {
        auto& connection = connections_[relay];
        connection.isUsable = true;
        if (!authors_.empty()) connection.socket->send(question());
        for (const auto& [number, pending] : pending_)
            if (!pending.takenBy.contains(relay) && !pending.refusedBy.contains(relay))
                connection.socket->send(pending.frame);
        connection.socket->next();
    }

    void take(std::size_t relay, const std::string& text) {
        const auto message = GuestRelayMessage::parse(text);
        switch (message.type) {
        case GuestRelayMessage::Type::event:
            retries_[relay].failures = 0;
            if (message.event && onEvent_) onEvent_(PositionEvent::of(*message.event));
            break;
        case GuestRelayMessage::Type::ok:
            retries_[relay].failures = 0;
            answer(relay, message);
            break;
        case GuestRelayMessage::Type::closed:
            // Also what a relay may say to the end of a question.
            if (!authors_.empty()) drop(relay, "it ended the question");
            break;
        case GuestRelayMessage::Type::other:
            if (text.starts_with("[\"EOSE\"")) retries_[relay].failures = 0;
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

    void drop(std::size_t relay, const std::string& reason) {
        note(relays_[relay] + " dropped: " + reason);
        auto& retry = retries_[relay];
        const auto delay = std::min<std::chrono::milliseconds>(
            timing_.retryDelay * (1 << std::min(retry.failures++, 10)), timing_.longestRetryDelay);
        cancel(connections_[relay]);
        retry.isDelayed = true;
        // An event that waits goes again over the next connection while its time lasts.
        loop_->after(delay, [this, relay] {
            retries_[relay].isDelayed = false;
            connectWhereNeeded();
        });
    }

    void cancel(Connection& connection) {
        const auto socket = std::move(connection.socket);
        connection = {};
        if (socket) socket->cancel();
    }

    void pingLater() {
        loop_->after(timing_.pingInterval, [this] {
            isPinging_ = isNeeded();
            if (!isPinging_) return;
            ping();
            pingLater();
        });
    }

    // Only a question is answered at any time. An event alone has its own limit.
    void ping() {
        if (authors_.empty()) return;
        for (std::size_t relay = 0; relay < connections_.size(); ++relay) {
            auto& connection = connections_[relay];
            if (!connection.isUsable) continue;
            if (connection.awaitsAnswer) {
                drop(relay, "it no longer answers");
                continue;
            }
            connection.awaitsAnswer = true;
            connection.socket->send(question());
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

    const std::shared_ptr<Loop> loop_;
    const std::vector<std::string> relays_;
    const RelaySocketFactory makeSocket_;
    const Timing timing_;
    std::vector<Connection> connections_;
    std::vector<Retry> retries_ = std::vector<Retry>(relays_.size());
    std::function<void(const std::string&)> log_;
    bool isClosed_ = false;
    bool isPinging_ = false;
    std::uint64_t lastNumber_ = 0;
    std::vector<std::string> authors_;
    std::function<void(const PositionEvent&)> onEvent_;
    std::uint64_t lastPending_ = 0;
    std::map<std::uint64_t, Pending> pending_;
};

RelayPositionTransport::RelayPositionTransport(std::vector<std::string> relays,
                                               RelaySocketFactory makeSocket, Timing timing)
    : sendLimit_(timing.sendLimit), loop_(std::make_shared<Loop>()),
      worker_(std::make_unique<Worker>(loop_, std::move(relays), std::move(makeSocket), timing)) {}

RelayPositionTransport::~RelayPositionTransport() {
    close();
    loop_->stop();
}

void RelayPositionTransport::setLog(std::function<void(const std::string&)> log) {
    loop_->perform([&] { worker_->setLog(std::move(log)); });
}

void RelayPositionTransport::send(const PositionEvent& event, Reach reach) {
    auto taken = std::make_shared<std::promise<bool>>();
    auto answer = taken->get_future();
    loop_->post([worker = worker_.get(), event, reach, taken,
                 deadline = Loop::Clock::now() + sendLimit_] {
        worker->post(event, reach, deadline, taken);
    });
    if (!answer.get())
        throw Error(Error::Code::other, reach == Reach::all ? "not every relay took the position"
                                                            : "no relay took the position");
}

void RelayPositionTransport::subscribe(const std::vector<std::string>& authors,
                                       std::function<void(const PositionEvent&)> onEvent) {
    loop_->perform([&] { worker_->subscribe(authors, std::move(onEvent)); });
}

void RelayPositionTransport::close() {
    loop_->perform([&] { worker_->close(); });
}

}  // namespace kannu::win
