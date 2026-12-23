#pragma once

#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "kannu/guest_signal.h"
#include "kannu/win/relay_socket.h"

namespace kannu::win::test {

// A relay in memory, with RelaySockets for its connections. As LoopbackRelay in Linux's tests:
// it hands every event it takes to every connection that asked for events and checks nothing.
class MemoryRelay {
public:
    enum class Answer { takes, refuses, nothing };
    // Whether a connection gets a message for each next(), or every one at once.
    enum class Delivery { asked, atOnce };

    void setAnswer(Answer answer) {
        std::lock_guard lock(mutex_);
        answer_ = answer;
    }
    // Whether an ask is answered with EOSE, as a relay that is still there does.
    void setAnswersAsks(bool answers) {
        std::lock_guard lock(mutex_);
        answersAsks_ = answers;
    }
    // Whether a connection to it opens.
    void setReachable(bool isReachable) {
        std::lock_guard lock(mutex_);
        isReachable_ = isReachable;
    }
    // The connections that asked for events now, every connection so far and every ask so far.
    int subscribers() {
        std::lock_guard lock(mutex_);
        return static_cast<int>(subscribers_.size());
    }
    int connections() {
        std::lock_guard lock(mutex_);
        return accepted_;
    }
    int asks() {
        std::lock_guard lock(mutex_);
        return asks_;
    }
    // Every room's event a device sent so far, and every message handed to one.
    int events() {
        std::lock_guard lock(mutex_);
        return events_;
    }
    int handed() {
        std::lock_guard lock(mutex_);
        return handed_;
    }

    // Leaves new connections waiting until release, as a relay slow to answer would.
    void hold() {
        std::lock_guard lock(mutex_);
        isHeld_ = true;
    }
    void release() {
        std::lock_guard lock(mutex_);
        isHeld_ = false;
        for (auto& [number, connection] : std::exchange(waiting_, {})) {
            const auto onConnected = connection.events.onConnected;
            connections_[number] = std::move(connection);
            onConnected();
        }
    }
    void dropAll() {
        std::lock_guard lock(mutex_);
        for (const auto& [number, connection] : std::exchange(connections_, {}))
            connection.events.onClosed("dropped by the test");
        subscribers_.clear();
    }
    // Has a message ready whenever a connection asks for one, without end.
    void flood() {
        std::lock_guard lock(mutex_);
        isFlooding_ = true;
        for (auto& [number, connection] : connections_) deliver(connection);
    }
    // Hands an event to every subscriber as it is, as if another device had sent it.
    void hand(const GuestRoomEvent& event) {
        say("[\"EVENT\",\"kannu\"," + event.json() + "]");
    }
    // Sends a message as it is to every subscriber.
    void say(const std::string& text) {
        std::lock_guard lock(mutex_);
        for (const int subscriber : subscribers_) tell(connections_[subscriber], text);
    }
    // What the first connection was opened with, for a test to call late.
    RelaySocket::Events firstEvents() {
        std::lock_guard lock(mutex_);
        return first_;
    }

    std::shared_ptr<RelaySocket> connect(RelaySocket::Events events,
                                         Delivery delivery = Delivery::asked) {
        std::lock_guard lock(mutex_);
        const int number = ++accepted_;
        if (number == 1) first_ = events;
        if (!isReachable_) {
            events.onClosed("nobody answers there");
        } else {
            (isHeld_ ? waiting_ : connections_)[number] = {events, delivery, false, {}};
            if (!isHeld_) events.onConnected();
        }
        return std::make_shared<Socket>(*this, number);
    }

private:
    class Socket final : public RelaySocket {
    public:
        Socket(MemoryRelay& relay, int number) : relay_(relay), number_(number) {}
        void send(std::string text) override { relay_.take(number_, text); }
        void next() override { relay_.next(number_); }
        void cancel() override { relay_.forget(number_); }

    private:
        MemoryRelay& relay_;
        int number_;
    };

    struct Connection {
        RelaySocket::Events events;
        Delivery delivery = Delivery::asked;
        bool isAsking = false;
        std::deque<std::string> texts;
    };

    void tell(Connection& connection, std::string text) {
        connection.texts.push_back(std::move(text));
        deliver(connection);
    }

    void deliver(Connection& connection) {
        if (isFlooding_ && connection.texts.empty())
            connection.texts.push_back("[\"NOTICE\",\"more\"]");
        while (!connection.texts.empty() &&
               (connection.isAsking || connection.delivery == Delivery::atOnce)) {
            connection.isAsking = false;
            ++handed_;
            std::string text = std::move(connection.texts.front());
            connection.texts.pop_front();
            connection.events.onText(std::move(text));
        }
    }

    void next(int number) {
        std::lock_guard lock(mutex_);
        const auto connection = connections_.find(number);
        if (connection == connections_.end()) return;
        connection->second.isAsking = true;
        deliver(connection->second);
    }

    void take(int number, const std::string& text) {
        std::lock_guard lock(mutex_);
        const auto connection = connections_.find(number);
        if (connection == connections_.end()) return;
        if (text.starts_with("[\"REQ\",")) {
            ++asks_;
            std::erase(subscribers_, number);
            subscribers_.push_back(number);
            if (answersAsks_) tell(connection->second, "[\"EOSE\",\"kannu\"]");
            return;
        }
        const std::string opening = "[\"EVENT\",";
        if (!text.starts_with(opening)) return;
        ++events_;
        if (answer_ == Answer::nothing) return;
        const std::string json = text.substr(opening.size(), text.size() - opening.size() - 1);
        const auto event = GuestRoomEvent::fromJson(json);
        if (!event) return;
        const bool takes = answer_ == Answer::takes;
        tell(connection->second, "[\"OK\",\"" + event->id +
                                     (takes ? "\",true,\"\"]" : "\",false,\"blocked: not here\"]"));
        if (!takes) return;
        for (const int subscriber : subscribers_)
            tell(connections_[subscriber], "[\"EVENT\",\"kannu\"," + json + "]");
    }

    void forget(int number) {
        std::lock_guard lock(mutex_);
        waiting_.erase(number);
        connections_.erase(number);
        std::erase(subscribers_, number);
    }

    std::mutex mutex_;
    Answer answer_ = Answer::takes;
    bool answersAsks_ = true;
    bool isReachable_ = true;
    bool isHeld_ = false;
    int accepted_ = 0;
    bool isFlooding_ = false;
    int asks_ = 0;
    int events_ = 0;
    int handed_ = 0;
    std::map<int, Connection> connections_;
    std::map<int, Connection> waiting_;
    std::vector<int> subscribers_;
    RelaySocket::Events first_;
};

}  // namespace kannu::win::test
