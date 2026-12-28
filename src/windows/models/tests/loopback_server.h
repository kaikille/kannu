#pragma once

// winsock2.h has to come before windows.h, which GoogleTest includes.
#include <winsock2.h>
#include <ws2tcpip.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace kannu::win::test {

inline bool sendAll(SOCKET client, const std::string& bytes) {
    for (std::size_t sent = 0; sent < bytes.size();) {
        const int count = ::send(client, bytes.data() + sent,
                                 static_cast<int>(bytes.size() - sent), 0);
        if (count <= 0) return false;
        sent += static_cast<std::size_t>(count);
    }
    return true;
}

// Empty when the connection closes before that.
inline std::string readExactly(SOCKET client, std::size_t size) {
    std::string bytes(size, '\0');
    for (std::size_t read = 0; read < size;) {
        const int count = recv(client, bytes.data() + read, static_cast<int>(size - read), 0);
        if (count <= 0) return {};
        read += static_cast<std::size_t>(count);
    }
    return bytes;
}

// Listens on 127.0.0.1 alone and serves each connection on a thread of its own. serve returns once
// the connection closes, which this going away does to every one.
class LoopbackServer {
public:
    explicit LoopbackServer(std::function<void(SOCKET client)> serve) : serve_(std::move(serve)) {
        WSADATA data;
        WSAStartup(MAKEWORD(2, 2), &data);
        listener_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof address);
        int size = sizeof address;
        getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &size);
        port_ = ntohs(address.sin_port);
        listen(listener_, SOMAXCONN);
        accepting_ = std::thread([this] { acceptAll(); });
    }
    ~LoopbackServer() {
        closesocket(listener_);
        accepting_.join();
        for (const SOCKET client : clients()) shutdown(client, SD_BOTH);
        for (auto& serving : serving_) serving.join();
        for (const SOCKET client : clients_) closesocket(client);
        WSACleanup();
    }
    LoopbackServer(const LoopbackServer&) = delete;
    LoopbackServer& operator=(const LoopbackServer&) = delete;

    std::string url(const std::string& scheme) const {
        return scheme + "://127.0.0.1:" + std::to_string(port_);
    }
    int accepted() const { return accepted_; }
    // The connections that have ended.
    int ended() const { return ended_; }

private:
    std::vector<SOCKET> clients() {
        std::lock_guard lock(mutex_);
        return clients_;
    }

    void acceptAll() {
        for (;;) {
            const SOCKET client = accept(listener_, nullptr, nullptr);
            if (client == INVALID_SOCKET) return;
            ++accepted_;
            {
                std::lock_guard lock(mutex_);
                clients_.push_back(client);
            }
            serving_.emplace_back([this, client] {
                serve_(client);
                ++ended_;
            });
        }
    }

    const std::function<void(SOCKET client)> serve_;
    SOCKET listener_ = INVALID_SOCKET;
    unsigned short port_ = 0;
    std::atomic<int> accepted_ = 0;
    std::atomic<int> ended_ = 0;
    std::mutex mutex_;
    std::vector<SOCKET> clients_;
    std::vector<std::thread> serving_;
    std::thread accepting_;
};

}  // namespace kannu::win::test
