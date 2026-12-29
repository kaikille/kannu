#pragma once

#include <algorithm>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "kannu/guest_signal.h"
#include "kannu/win/relay_socket.h"

namespace kannu::win::test {

// A relay for positions in memory, with RelaySockets for its connections. As PositionRelay in
// Linux's tests: it keeps the newest event of each key and checks nothing.
class MemoryPositionRelay {
public:
    // Ends every connection and opens no new one until startAgain.
    void stop() {
        std::lock_guard lock(mutex_);
        isStopped_ = true;
        drop();
    }
    void startAgain() {
        std::lock_guard lock(mutex_);
        isStopped_ = false;
    }
    void dropAll() {
        std::lock_guard lock(mutex_);
        drop();
    }
    // How it answers an event: it takes it for an empty reason, refuses it for another, and without
    // one says nothing.
    void answer(std::optional<std::string> reason) {
        std::lock_guard lock(mutex_);
        reason_ = std::move(reason);
    }
    void say(const std::string& text) {
        std::lock_guard lock(mutex_);
        for (auto& [number, connection] : connections_) tell(connection, text);
    }
    // Hears and says nothing on the connections there are, which stay open.
    void freeze() {
        std::lock_guard lock(mutex_);
        for (auto& [number, connection] : connections_) connection.isFrozen = true;
    }

    int open() {
        std::lock_guard lock(mutex_);
        return static_cast<int>(connections_.size());
    }
    int connections() {
        std::lock_guard lock(mutex_);
        return accepted_;
    }
    // The authors that each open connection asks for.
    std::vector<std::vector<std::string>> asked() {
        std::lock_guard lock(mutex_);
        std::vector<std::vector<std::string>> asked;
        for (const auto& [number, connection] : connections_)
            if (!connection.authors.empty()) asked.push_back(connection.authors);
        return asked;
    }
    std::vector<std::string> taken() {
        std::lock_guard lock(mutex_);
        return taken_;
    }

    std::shared_ptr<RelaySocket> connect(RelaySocket::Events events) {
        std::lock_guard lock(mutex_);
        const int number = ++lastNumber_;
        if (isStopped_) {
            events.onClosed("nobody answers there");
        } else {
            ++accepted_;
            connections_[number].events = events;
            events.onConnected();
        }
        return std::make_shared<Socket>(*this, number);
    }

private:
    class Socket final : public RelaySocket {
    public:
        Socket(MemoryPositionRelay& relay, int number) : relay_(relay), number_(number) {}
        void send(std::string text) override { relay_.take(number_, text); }
        void next() override { relay_.next(number_); }
        void cancel() override { relay_.forget(number_); }

    private:
        MemoryPositionRelay& relay_;
        int number_;
    };

    struct Connection {
        RelaySocket::Events events;
        bool isAsking = false;
        bool isFrozen = false;
        std::deque<std::string> texts;
        std::vector<std::string> authors;
    };

    // The keys between the brackets of a question's authors.
    static std::vector<std::string> authorsOf(const std::string& request) {
        const std::string opening = "\"authors\":[";
        const auto start = request.find(opening) + opening.size();
        const std::string listed = request.substr(start, request.find(']', start) - start);
        std::vector<std::string> authors;
        for (std::size_t at = 1; at < listed.size(); at += 67)
            authors.push_back(listed.substr(at, 64));
        return authors;
    }

    void drop() {
        for (const auto& [number, connection] : std::exchange(connections_, {}))
            connection.events.onClosed("dropped by the test");
    }

    void tell(Connection& connection, std::string text) {
        connection.texts.push_back(std::move(text));
        deliver(connection);
    }

    void deliver(Connection& connection) {
        if (connection.isFrozen || !connection.isAsking || connection.texts.empty()) return;
        connection.isAsking = false;
        std::string text = std::move(connection.texts.front());
        connection.texts.pop_front();
        connection.events.onText(std::move(text));
    }

    void next(int number) {
        std::lock_guard lock(mutex_);
        const auto found = connections_.find(number);
        if (found == connections_.end()) return;
        found->second.isAsking = true;
        deliver(found->second);
    }

    void take(int number, const std::string& text) {
        std::lock_guard lock(mutex_);
        const auto found = connections_.find(number);
        if (found == connections_.end() || found->second.isFrozen) return;
        Connection& connection = found->second;
        if (text.starts_with("[\"REQ\",")) {
            connection.authors = authorsOf(text);
            for (const auto& author : connection.authors)
                if (const auto newest = newest_.find(author); newest != newest_.end())
                    tell(connection, handed(newest->second));
            tell(connection, R"(["EOSE","kannu"])");
        } else if (text.starts_with("[\"CLOSE\",")) {
            connection.authors.clear();
        } else {
            const std::string opening = "[\"EVENT\",";
            const auto event = GuestRoomEvent::fromJson(
                text.substr(opening.size(), text.size() - opening.size() - 1));
            if (event) takeEvent(connection, *event);
        }
    }

    void takeEvent(Connection& sender, const GuestRoomEvent& event) {
        if (!reason_) return;
        tell(sender, "[\"OK\",\"" + event.id + "\"," + (reason_->empty() ? "true" : "false") +
                         ",\"" + *reason_ + "\"]");
        if (!reason_->empty()) return;
        taken_.push_back(event.id);
        newest_.insert_or_assign(event.pubkey, event);
        for (auto& [number, connection] : connections_)
            if (std::ranges::find(connection.authors, event.pubkey) != connection.authors.end())
                tell(connection, handed(event));
    }

    static std::string handed(const GuestRoomEvent& event) {
        return "[\"EVENT\",\"kannu\"," + event.json() + "]";
    }

    void forget(int number) {
        std::lock_guard lock(mutex_);
        connections_.erase(number);
    }

    std::mutex mutex_;
    std::optional<std::string> reason_ = std::string();
    bool isStopped_ = false;
    int accepted_ = 0;
    int lastNumber_ = 0;
    std::map<int, Connection> connections_;
    std::map<std::string, GuestRoomEvent> newest_;
    std::vector<std::string> taken_;
};

}  // namespace kannu::win::test
