#pragma once

#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "kannu/guest_room_transport.h"
#include "kannu/models.h"

namespace kannu::test {

// A relay in memory. What one transport sends reaches every transport open for that room, the
// sender's own too, as a relay delivers it: once each, only whole and signed, and on the
// sending thread.
class FakeGuestRelay {
public:
    void setRefuses(bool refuses) {
        std::lock_guard lock(mutex_);
        refuses_ = refuses;
    }
    // A relay that answers nobody until it is let go: what is sent meanwhile waits.
    void setHolds(bool holds) {
        std::lock_guard lock(mutex_);
        holds_ = holds;
        changed_.notify_all();
    }
    // How many sends wait for that.
    int waitingCount() {
        std::lock_guard lock(mutex_);
        return waiting_;
    }
    int subscriberCount() {
        std::lock_guard lock(mutex_);
        return static_cast<int>(subscribers_.size());
    }
    // Every event the relay took, in order.
    std::vector<GuestRoomEvent> events() {
        std::lock_guard lock(mutex_);
        return events_;
    }

    void carry(const GuestRoomEvent& event) {
        std::vector<std::shared_ptr<Subscriber>> reached;
        {
            std::unique_lock lock(mutex_);
            ++waiting_;
            changed_.wait(lock, [this] { return !holds_; });
            --waiting_;
            if (refuses_)
                throw Error(Error::Code::guestRelaysUnreachable, "the fake relay refuses");
            events_.push_back(event);
            for (const auto& [id, subscriber] : subscribers_) reached.push_back(subscriber);
        }
        for (const auto& subscriber : reached) {
            std::lock_guard running(subscriber->running);
            if (subscriber->isActive && subscriber->filter.takes(event, subscriber->roomId))
                subscriber->onEvent(event);
        }
    }

    int subscribe(std::string roomId, std::function<void(const GuestRoomEvent&)> onEvent) {
        auto subscriber = std::make_shared<Subscriber>();
        subscriber->roomId = std::move(roomId);
        subscriber->onEvent = std::move(onEvent);
        std::lock_guard lock(mutex_);
        const int id = next_++;
        subscribers_.emplace(id, std::move(subscriber));
        return id;
    }

    // Waits for a delivery to that subscriber that is under way.
    void unsubscribe(int id) {
        std::shared_ptr<Subscriber> subscriber;
        {
            std::lock_guard lock(mutex_);
            auto found = subscribers_.find(id);
            if (found == subscribers_.end()) return;
            subscriber = std::move(found->second);
            subscribers_.erase(found);
        }
        std::lock_guard running(subscriber->running);
        subscriber->isActive = false;
    }

private:
    struct Subscriber {
        std::mutex running;
        bool isActive = true;
        std::string roomId;
        std::function<void(const GuestRoomEvent&)> onEvent;
        GuestEventFilter filter;
    };

    std::mutex mutex_;
    std::condition_variable changed_;
    bool refuses_ = false;
    bool holds_ = false;
    int waiting_ = 0;
    int next_ = 0;
    std::map<int, std::shared_ptr<Subscriber>> subscribers_;
    std::vector<GuestRoomEvent> events_;
};

class FakeGuestRoomTransport final : public GuestRoomTransport {
public:
    explicit FakeGuestRoomTransport(std::shared_ptr<FakeGuestRelay> relay)
        : relay_(std::move(relay)) {}
    ~FakeGuestRoomTransport() override { close(); }

    void open(const std::string& roomId,
              std::function<void(const GuestRoomEvent&)> onEvent) override {
        close();
        const int id = relay_->subscribe(roomId, std::move(onEvent));
        std::lock_guard lock(mutex_);
        id_ = id;
    }

    void send(const GuestRoomEvent& event) override { relay_->carry(event); }

    void close() override {
        std::optional<int> id;
        {
            std::lock_guard lock(mutex_);
            id.swap(id_);
        }
        if (id) relay_->unsubscribe(*id);
    }

private:
    const std::shared_ptr<FakeGuestRelay> relay_;
    std::mutex mutex_;
    std::optional<int> id_;
};

}  // namespace kannu::test
