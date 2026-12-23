#include "kannu/win/relay_guest_room_transport.h"

#include <condition_variable>
#include <cstdint>
#include <ctime>
#include <future>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <thread>

#include "kannu/models.h"

namespace kannu::win {

// A thread that runs what it is given, in order and each at its time, until it is stopped.
class RelayGuestRoomTransport::Loop {
public:
    using Clock = std::chrono::steady_clock;

    Loop() : thread_([this] { run(); }) {}
    ~Loop() { stop(); }

    void post(std::function<void()> work) { after(std::chrono::milliseconds(0), std::move(work)); }

    void after(std::chrono::milliseconds delay, std::function<void()> work) {
        at(Clock::now() + delay, std::move(work));
    }

    void at(Clock::time_point time, std::function<void()> work) {
        {
            std::lock_guard lock(mutex_);
            if (isStopped_) return;
            due_.emplace(time, std::move(work));
        }
        wake_.notify_one();
    }

    // Runs body on the thread and waits for it.
    void perform(const std::function<void()>& body) {
        if (std::this_thread::get_id() == thread_.get_id()) return body();
        const auto done = std::make_shared<std::promise<void>>();
        post([&body, done] {
            body();
            done->set_value();
        });
        done->get_future().wait();
    }

    // Called by the transport alone, once nothing it waits for is left.
    void stop() {
        std::multimap<Clock::time_point, std::function<void()>> dropped;
        {
            std::lock_guard lock(mutex_);
            isStopped_ = true;
            dropped.swap(due_);
        }
        wake_.notify_one();
        if (thread_.joinable()) thread_.join();
    }

private:
    void run() {
        std::unique_lock lock(mutex_);
        while (!isStopped_) {
            if (due_.empty()) {
                wake_.wait(lock);
                continue;
            }
            const auto first = due_.begin()->first;
            if (first > Clock::now()) {
                wake_.wait_until(lock, first);
                continue;
            }
            auto work = std::move(due_.extract(due_.begin()).mapped());
            lock.unlock();
            work();
            work = nullptr;
            lock.lock();
        }
    }

    std::mutex mutex_;
    std::condition_variable wake_;
    std::multimap<Clock::time_point, std::function<void()>> due_;
    bool isStopped_ = false;
    std::thread thread_;
};

// The transport's state, touched only on the loop's thread.
class RelayGuestRoomTransport::Worker {
public:
    using Taken = std::shared_ptr<std::promise<bool>>;

    Worker(std::shared_ptr<Loop> loop, std::vector<std::string> relays,
           RelaySocketFactory makeSocket, Timing timing)
        : loop_(std::move(loop)), relays_(std::move(relays)), makeSocket_(std::move(makeSocket)),
          timing_(timing), connections_(relays_.size()) {}

    void setLog(std::function<void(const std::string&)> log) { log_ = std::move(log); }

    void open(const std::string& roomId, std::function<void(const GuestRoomEvent&)> onEvent) {
        close();
        roomId_ = roomId;
        onEvent_ = std::move(onEvent);
        for (std::size_t relay = 0; relay < relays_.size(); ++relay) connectTo(relay);
        pingLater();
    }

    void post(const GuestRoomEvent& event, Loop::Clock::time_point deadline, Taken taken) {
        if (!roomId_ || relays_.empty()) {
            taken->set_value(false);
            return;
        }
        auto& pending = pending_[event.id];
        pending.frame = event.frame();
        pending.waiting.push_back(std::move(taken));
        for (auto& connection : connections_)
            if (connection.isUsable) connection.socket->send(pending.frame);
        loop_->at(deadline, [this, id = event.id, stay = stay_] {
            if (stay == stay_) settle(id, false);
        });
    }

    void close() {
        ++stay_;
        roomId_.reset();
        onEvent_ = nullptr;
        filter_ = GuestEventFilter();
        for (auto& connection : connections_) cancel(connection);
        while (!pending_.empty()) settle(pending_.begin()->first, false);
    }

private:
    struct Connection {
        std::shared_ptr<RelaySocket> socket;
        // Tells this socket's events from those of the ones before it. 0 without a socket.
        std::uint64_t number = 0;
        // Whether the room's events were asked for on this socket.
        bool isUsable = false;
        bool awaitsAnswer = false;
    };

    struct Pending {
        std::string frame;
        std::set<std::size_t> refusedBy;
        std::vector<Taken> waiting;
    };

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
        events.onConnected = [this, relay, forward] {
            forward([this, relay] {
                ask(relay);
                connections_[relay].isUsable = true;
                for (const auto& [id, pending] : pending_)
                    connections_[relay].socket->send(pending.frame);
                connections_[relay].socket->next();
            });
        };
        events.onText = [this, relay, number, forward](std::string text) {
            forward([this, relay, number, text = std::move(text)] {
                connections_[relay].awaitsAnswer = false;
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

    void ask(std::size_t relay) {
        connections_[relay].socket->send(
            GuestRelayMessage::request(*roomId_, static_cast<std::int64_t>(std::time(nullptr))));
    }

    void take(std::size_t relay, const std::string& text) {
        const auto message = GuestRelayMessage::parse(text);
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
            drop(relay, "it closed the subscription");
            break;
        case GuestRelayMessage::Type::other:
            break;
        }
    }

    void drop(std::size_t relay, const std::string& reason) {
        note(relays_[relay] + " dropped: " + reason);
        cancel(connections_[relay]);
        std::vector<std::string> ids;
        for (const auto& [id, pending] : pending_) ids.push_back(id);
        for (const auto& id : ids) refuse(id, relay);
        loop_->after(timing_.retryDelay, [this, relay, stay = stay_] {
            if (stay == stay_ && !connections_[relay].socket) connectTo(relay);
        });
    }

    void cancel(Connection& connection) {
        const auto socket = std::move(connection.socket);
        connection = {};
        if (socket) socket->cancel();
    }

    void pingLater() {
        loop_->after(timing_.pingInterval, [this, stay = stay_] {
            if (stay != stay_) return;
            ping();
            pingLater();
        });
    }

    void ping() {
        for (std::size_t relay = 0; relay < connections_.size(); ++relay) {
            auto& connection = connections_[relay];
            if (!connection.isUsable) continue;
            if (connection.awaitsAnswer) {
                drop(relay, "it no longer answers");
                continue;
            }
            connection.awaitsAnswer = true;
            ask(relay);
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

    const std::shared_ptr<Loop> loop_;
    const std::vector<std::string> relays_;
    const RelaySocketFactory makeSocket_;
    const Timing timing_;
    std::vector<Connection> connections_;
    std::function<void(const std::string&)> log_;
    // Counts the times the room was opened or closed, so a timer of an earlier stay does nothing.
    std::uint64_t stay_ = 0;
    std::uint64_t lastNumber_ = 0;
    std::optional<std::string> roomId_;
    std::function<void(const GuestRoomEvent&)> onEvent_;
    GuestEventFilter filter_;
    std::map<std::string, Pending> pending_;
};

RelayGuestRoomTransport::RelayGuestRoomTransport(std::vector<std::string> relays,
                                                 RelaySocketFactory makeSocket, Timing timing)
    : takeTimeout_(timing.takeTimeout), loop_(std::make_shared<Loop>()),
      worker_(std::make_unique<Worker>(loop_, std::move(relays), std::move(makeSocket), timing)) {
}

RelayGuestRoomTransport::~RelayGuestRoomTransport() {
    close();
    loop_->stop();
}

void RelayGuestRoomTransport::setLog(std::function<void(const std::string&)> log) {
    loop_->perform([&] { worker_->setLog(std::move(log)); });
}

void RelayGuestRoomTransport::open(const std::string& roomId,
                                   std::function<void(const GuestRoomEvent&)> onEvent) {
    loop_->perform([&] { worker_->open(roomId, std::move(onEvent)); });
}

void RelayGuestRoomTransport::send(const GuestRoomEvent& event) {
    auto taken = std::make_shared<std::promise<bool>>();
    auto answer = taken->get_future();
    loop_->post([worker = worker_.get(), event, taken,
                 deadline = Loop::Clock::now() + takeTimeout_] {
        worker->post(event, deadline, taken);
    });
    if (!answer.get())
        throw Error(Error::Code::guestRelaysUnreachable, "no relay took the guest room's event");
}

void RelayGuestRoomTransport::close() {
    loop_->perform([&] { worker_->close(); });
}

}  // namespace kannu::win
