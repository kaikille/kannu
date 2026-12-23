#pragma once

// Of POSIX sockets.
#ifndef _WIN32

#include <arpa/inet.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <list>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

namespace kannu::test {

// Stands in front of a relay on this machine and hands everything on as if that were far away,
// until a test has it fall silent as a connection does after a sleep or a change of network: it
// stays open, and nothing comes through.
class SilentRelay {
public:
    // How long everything takes in each direction. Marmot mostly does not list a group whose relay
    // answers within a millisecond or two, so its answer would not count (src/docs/design.md).
    static constexpr std::chrono::milliseconds distance{20};

    // What a connection made from now on meets.
    enum class Next {
        answers,
        // The relay takes the connection and then says nothing more.
        silent,
        // Nothing answers the request for the connection.
        unanswered,
        // It is closed at once.
        closed,
    };

    // The port of a relay such as ws://127.0.0.1:7777. Empty for one that is elsewhere.
    static std::optional<std::uint16_t> portOf(const std::string& relay) {
        const std::string here = "ws://127.0.0.1:";
        if (!relay.starts_with(here)) return std::nullopt;
        return static_cast<std::uint16_t>(std::stoi(relay.substr(here.size())));
    }

    explicit SilentRelay(std::uint16_t relayPort)
        : relayPort_(relayPort), listening_(::socket(AF_INET, SOCK_STREAM, 0)) {
        sockaddr_in address = here(0);
        socklen_t size = sizeof address;
        if (listening_ < 0 ||
            ::bind(listening_, reinterpret_cast<sockaddr*>(&address), size) != 0 ||
            ::listen(listening_, 16) != 0 ||
            ::getsockname(listening_, reinterpret_cast<sockaddr*>(&address), &size) != 0)
            throw std::runtime_error("the silent relay has no port");
        port_ = ntohs(address.sin_port);
        accepting_ = std::thread([this] { accept(); });
    }
    ~SilentRelay() {
        isStopping_ = true;
        accepting_.join();
        for (auto& connection : connections_) connection.thread.join();
        ::close(listening_);
    }

    SilentRelay(const SilentRelay&) = delete;
    SilentRelay& operator=(const SilentRelay&) = delete;

    std::string url() const { return "ws://127.0.0.1:" + std::to_string(port_); }

    // Every connection that is open now.
    void silence() {
        std::lock_guard lock(mutex_);
        for (auto& connection : connections_) connection.isSilent = true;
    }
    void setNext(Next next) { next_ = next; }
    // How long the relay's information document takes from now on. It comes over a connection of
    // its own, which setNext has no say in then.
    void setDocumentDelay(std::chrono::seconds delay) { documentDelay_ = delay; }
    // How many times the document was asked for since the last delay was set.
    int documents() const { return documents_; }

private:
    struct Connection {
        int client = -1;
        std::atomic<bool> isSilent = false;
        std::thread thread;
    };

    static sockaddr_in here(std::uint16_t port) {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        return address;
    }

    // Whether there is something to read, looked at for a tenth of a second.
    static bool isReady(pollfd* each, nfds_t count) { return ::poll(each, count, 100) > 0; }

    void accept() {
        while (!isStopping_) {
            pollfd next{listening_, POLLIN, 0};
            if (!isReady(&next, 1)) continue;
            const int client = ::accept(listening_, nullptr, nullptr);
            if (client < 0) continue;
            std::lock_guard lock(mutex_);
            Connection& connection = connections_.emplace_back();
            connection.client = client;
            connection.thread = std::thread([this, &connection] { carry(connection); });
        }
    }

    // Whether the client asks for the document and not for a connection, and then waits as long as
    // that is to take.
    bool waitsForDocument(int client) {
        const auto delay = documentDelay_.load();
        if (delay == delay.zero()) return false;
        char start[4096];
        ssize_t count = 0;
        const auto end = [&] { return std::string_view(start, std::max<ssize_t>(count, 0)); };
        while (!isStopping_ && end().find("\r\n\r\n") == std::string_view::npos) {
            pollfd each{client, POLLIN, 0};
            if (isReady(&each, 1)) count = ::recv(client, start, sizeof start, MSG_PEEK);
            if (count <= 0 && each.revents != 0) return false;
        }
        if (end().find("nostr+json") == std::string_view::npos ||
            end().find("websocket") != std::string_view::npos)
            return false;
        ++documents_;
        const auto due = std::chrono::steady_clock::now() + delay;
        while (!isStopping_ && std::chrono::steady_clock::now() < due)
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        return true;
    }

    void carry(Connection& connection) {
        const int relay = ::socket(AF_INET, SOCK_STREAM, 0);
        const sockaddr_in address = here(relayPort_);
        const Next set = next_;
        const Next next = waitsForDocument(connection.client) ? Next::answers : set;
        connection.isSilent = next == Next::unanswered;
        bool isOpen =
            next != Next::closed &&
            ::connect(relay, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0;
        while (isOpen && !isStopping_) {
            pollfd both[]{{connection.client, POLLIN, 0}, {relay, POLLIN, 0}};
            if (!isReady(both, 2)) continue;
            for (const auto& [from, to] :
                 {std::pair{&both[0], relay}, std::pair{&both[1], connection.client}}) {
                if (from->revents == 0) continue;
                char buffer[16384];
                const auto count = ::recv(from->fd, buffer, sizeof buffer, 0);
                isOpen = isOpen && count > 0;
                if (!isOpen || connection.isSilent) continue;
                std::this_thread::sleep_for(distance);
                isOpen = ::send(to, buffer, count, MSG_NOSIGNAL) == count;
                if (next == Next::silent && from->fd == relay) connection.isSilent = true;
            }
        }
        ::close(relay);
        ::close(connection.client);
    }

    const std::uint16_t relayPort_;
    const int listening_;
    std::uint16_t port_ = 0;
    std::atomic<Next> next_ = Next::answers;
    std::atomic<std::chrono::seconds> documentDelay_{};
    std::atomic<int> documents_ = 0;
    std::atomic<bool> isStopping_ = false;
    std::mutex mutex_;
    std::list<Connection> connections_;
    std::thread accepting_;
};

}  // namespace kannu::test

#endif
