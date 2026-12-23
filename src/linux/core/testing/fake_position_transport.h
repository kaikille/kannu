#pragma once

#include <algorithm>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "kannu/models.h"
#include "kannu/position_transport.h"

namespace kannu::test {

// A relay in memory that keeps the newest event of each key and hands it to whoever asks for that
// key, then each next one on the sending thread. It has no clock, so nothing expires there: a
// real relay may keep an expired event too.
class FakePositionRelay {
public:
    void setRefuses(bool refuses) {
        std::lock_guard lock(mutex_);
        refuses_ = refuses;
    }
    // Runs before the relay takes an event, on the sending thread.
    void onSend(std::function<void(const PositionEvent&)> before) {
        std::lock_guard lock(mutex_);
        before_ = std::move(before);
    }
    // Every event the relay took, in order.
    std::vector<PositionEvent> events() {
        std::lock_guard lock(mutex_);
        return events_;
    }
    // What it was asked for, in order.
    std::vector<std::vector<std::string>> asked() {
        std::lock_guard lock(mutex_);
        return asked_;
    }
    // The keys that it hands events of to someone now.
    std::set<std::string> watched() {
        std::lock_guard lock(mutex_);
        std::set<std::string> authors;
        for (const auto& [id, subscriber] : subscribers_)
            authors.insert(subscriber->authors.begin(), subscriber->authors.end());
        return authors;
    }

    void carry(const PositionEvent& event) {
        std::function<void(const PositionEvent&)> before;
        {
            std::lock_guard lock(mutex_);
            before = before_;
        }
        if (before) before(event);
        {
            std::lock_guard lock(mutex_);
            if (refuses_) throw Error(Error::Code::other, "the fake relay refuses");
            events_.push_back(event);
            const auto kept = kept_.find(event.pubkey);
            if (kept != kept_.end() && kept->second.createdAt >= event.createdAt) return;
            kept_.insert_or_assign(event.pubkey, event);
        }
        push(event);
    }

    // Hands an event to those who asked for its key and keeps nothing, as a relay that repeats or
    // makes up an event would.
    void push(const PositionEvent& event) {
        std::vector<std::shared_ptr<Subscriber>> reached;
        {
            std::lock_guard lock(mutex_);
            for (const auto& [id, subscriber] : subscribers_) reached.push_back(subscriber);
        }
        for (const auto& subscriber : reached) {
            std::lock_guard running(subscriber->running);
            const auto& authors = subscriber->authors;
            if (subscriber->isActive &&
                std::find(authors.begin(), authors.end(), event.pubkey) != authors.end())
                subscriber->onEvent(event);
        }
    }

    int subscribe(std::vector<std::string> authors,
                  std::function<void(const PositionEvent&)> onEvent) {
        auto subscriber = std::make_shared<Subscriber>();
        subscriber->authors = std::move(authors);
        subscriber->onEvent = std::move(onEvent);
        std::lock_guard running(subscriber->running);
        std::vector<PositionEvent> kept;
        int id = 0;
        {
            std::lock_guard lock(mutex_);
            asked_.push_back(subscriber->authors);
            for (const auto& author : subscriber->authors)
                if (const auto found = kept_.find(author); found != kept_.end())
                    kept.push_back(found->second);
            id = next_++;
            subscribers_.emplace(id, subscriber);
        }
        for (const auto& event : kept) subscriber->onEvent(event);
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
        std::vector<std::string> authors;
        std::function<void(const PositionEvent&)> onEvent;
    };

    std::mutex mutex_;
    bool refuses_ = false;
    std::function<void(const PositionEvent&)> before_;
    int next_ = 0;
    std::map<int, std::shared_ptr<Subscriber>> subscribers_;
    std::map<std::string, PositionEvent> kept_;
    std::vector<PositionEvent> events_;
    std::vector<std::vector<std::string>> asked_;
};

class FakePositionTransport final : public PositionTransport {
public:
    explicit FakePositionTransport(std::vector<std::shared_ptr<FakePositionRelay>> relays)
        : relays_(std::move(relays)) {}
    ~FakePositionTransport() override { close(); }

    void send(const PositionEvent& event, Reach reach) override {
        if (isClosed_) throw Error(Error::Code::other, "the fake transport is closed");
        std::size_t taken = 0;
        std::optional<Error> refusal;
        for (const auto& relay : relays_) {
            try {
                relay->carry(event);
                ++taken;
            } catch (const Error& error) {
                refusal = error;
            }
        }
        if (refusal && (reach == Reach::all || taken == 0)) throw *refusal;
    }

    void subscribe(const std::vector<std::string>& authors,
                   std::function<void(const PositionEvent&)> onEvent) override {
        unsubscribe();
        if (authors.empty()) return;
        std::vector<int> ids;
        for (const auto& relay : relays_) ids.push_back(relay->subscribe(authors, onEvent));
        std::lock_guard lock(mutex_);
        ids_ = std::move(ids);
    }

    void close() override {
        isClosed_ = true;
        unsubscribe();
    }

private:
    void unsubscribe() {
        std::vector<int> ids;
        {
            std::lock_guard lock(mutex_);
            ids.swap(ids_);
        }
        for (std::size_t i = 0; i < ids.size(); ++i) relays_[i]->unsubscribe(ids[i]);
    }

    const std::vector<std::shared_ptr<FakePositionRelay>> relays_;
    std::atomic<bool> isClosed_ = false;
    std::mutex mutex_;
    std::vector<int> ids_;
};

}  // namespace kannu::test
