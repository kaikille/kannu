// winsock2.h has to come before windows.h, which GoogleTest includes.
#include <winsock2.h>
#include <ws2tcpip.h>

#include <gtest/gtest.h>

#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>

#include <atomic>
#include <condition_variable>
#include <thread>

#include "kannu/win/win_http_relay_socket.h"
#include "memory_relay.h"
#include "transport_test_support.h"

namespace kannu::win {
namespace {

using namespace std::chrono_literals;
using kannu::test::roomId;
using test::eventOf;
using test::eventually;
using test::failsUnreachable;
using test::Heard;
using test::MemoryRelay;
using test::quick;
using test::timed;

std::string acceptKey(const std::string& key) {
    std::string text = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    UCHAR hash[20];
    BCryptHash(BCRYPT_SHA1_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(text.data()),
               static_cast<ULONG>(text.size()), hash, sizeof hash);
    char encoded[64];
    DWORD size = sizeof encoded;
    CryptBinaryToStringA(hash, sizeof hash, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, encoded,
                         &size);
    return {encoded, size};
}

// A MemoryRelay behind WebSockets on 127.0.0.1.
class LoopbackRelay {
public:
    explicit LoopbackRelay(MemoryRelay& relay) : relay_(relay) {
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
    ~LoopbackRelay() {
        closesocket(listener_);
        accepting_.join();
        for (const SOCKET client : clients()) shutdown(client, SD_BOTH);
        for (auto& serving : serving_) serving.join();
        for (const SOCKET client : clients_) closesocket(client);
        WSACleanup();
    }

    std::string url(const std::string& scheme = "ws") const {
        return scheme + "://127.0.0.1:" + std::to_string(port_);
    }
    // What a request gets in place of a WebSocket, and nothing at all when empty.
    void setAnswer(std::string answer) {
        std::lock_guard lock(mutex_);
        answer_ = std::move(answer);
    }
    // The most bytes a frame of a text message carries.
    void setFrameSize(std::size_t size) { frameSize_ = size; }
    int accepted() const { return accepted_; }
    // The connections that have ended.
    int ended() const { return ended_; }
    // What the last connection to say something has said, as far as its request goes.
    std::string request() {
        std::lock_guard lock(mutex_);
        return request_;
    }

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
                serve(client);
                ++ended_;
            });
        }
    }

    static bool sendAll(SOCKET client, const std::string& bytes) {
        for (std::size_t sent = 0; sent < bytes.size();) {
            const int count = ::send(client, bytes.data() + sent,
                                     static_cast<int>(bytes.size() - sent), 0);
            if (count <= 0) return false;
            sent += static_cast<std::size_t>(count);
        }
        return true;
    }
    static std::string readExactly(SOCKET client, std::size_t size) {
        std::string bytes(size, '\0');
        for (std::size_t read = 0; read < size;) {
            const int count = recv(client, bytes.data() + read, static_cast<int>(size - read), 0);
            if (count <= 0) return {};
            read += static_cast<std::size_t>(count);
        }
        return bytes;
    }

    static std::string frame(int opcode, bool isLast, const std::string& payload) {
        std::string bytes(1, static_cast<char>((isLast ? 0x80 : 0) | opcode));
        const std::size_t size = payload.size();
        if (size < 126) {
            bytes += static_cast<char>(size);
        } else {
            const int count = size < 65536 ? 2 : 8;
            bytes += static_cast<char>(count == 2 ? 126 : 127);
            for (int i = count - 1; i >= 0; --i)
                bytes += static_cast<char>((static_cast<std::uint64_t>(size) >> (8 * i)) & 0xff);
        }
        return bytes + payload;
    }

    void sendText(SOCKET client, const std::string& text) {
        std::string bytes;
        const std::size_t step = frameSize_;
        for (std::size_t at = 0; at == 0 || at < text.size(); at += step)
            bytes += frame(at == 0 ? 1 : 0, at + step >= text.size(), text.substr(at, step));
        sendAll(client, bytes);
    }

    void serve(SOCKET client) {
        std::string request;
        while (request.find("\r\n\r\n") == std::string::npos) {
            const std::string next = readExactly(client, 1);
            if (next.empty()) return;
            request += next;
            std::lock_guard lock(mutex_);
            request_ = request;
        }
        std::optional<std::string> answer;
        {
            std::lock_guard lock(mutex_);
            answer = answer_;
        }
        if (answer) {
            if (!answer->empty()) {
                sendAll(client, *answer);
                shutdown(client, SD_SEND);
            }
            readExactly(client, 1);
            return;
        }
        const std::string header = "Sec-WebSocket-Key: ";
        const auto start = request.find(header) + header.size();
        const std::string key = request.substr(start, request.find("\r\n", start) - start);
        sendAll(client, "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
                        "Connection: Upgrade\r\nSet-Cookie: device=1; Path=/\r\n"
                        "Sec-WebSocket-Accept: " +
                            acceptKey(key) + "\r\n\r\n");

        RelaySocket::Events events;
        events.onConnected = [] {};
        events.onText = [this, client](std::string text) { sendText(client, text); };
        events.onClosed = [client](std::string) { shutdown(client, SD_BOTH); };
        const auto connection =
            relay_.connect(std::move(events), MemoryRelay::Delivery::atOnce);
        while (const auto text = readText(client)) connection->send(*text);
        connection->cancel();
    }

    // The next text message, each of which WinHTTP sends as one frame.
    static std::optional<std::string> readText(SOCKET client) {
        for (;;) {
            const std::string head = readExactly(client, 2);
            if (head.empty()) return std::nullopt;
            const int opcode = head[0] & 0x0f;
            std::uint64_t size = head[1] & 0x7f;
            if (size >= 126) {
                const std::string longer = readExactly(client, size == 126 ? 2 : 8);
                size = 0;
                for (const char byte : longer) size = (size << 8) | static_cast<UCHAR>(byte);
            }
            const std::string mask = readExactly(client, 4);
            std::string payload = readExactly(client, static_cast<std::size_t>(size));
            for (std::size_t i = 0; i < payload.size(); ++i) payload[i] ^= mask[i % 4];
            if (opcode == 1) return payload;
            if (opcode == 8) return std::nullopt;
        }
    }

    MemoryRelay& relay_;
    SOCKET listener_ = INVALID_SOCKET;
    unsigned short port_ = 0;
    std::atomic<int> accepted_ = 0;
    std::atomic<int> ended_ = 0;
    std::atomic<std::size_t> frameSize_ = 1 << 24;
    std::mutex mutex_;
    std::optional<std::string> answer_;
    std::string request_;
    std::vector<SOCKET> clients_;
    std::vector<std::thread> serving_;
    std::thread accepting_;
};

// What one socket reported. Its events may still come once this is gone, until WinHTTP has closed
// the socket's handles, so they hold what they write to.
class Report {
public:
    ~Report() {
        change([](State& state) { state.isOver = true; });
        if (reading_.joinable()) reading_.join();
    }

    RelaySocket::Events events() {
        return {[state = state_] {
                    state->add([&] { state->isConnected = state->isWanted = true; });
                },
                [state = state_](std::string text) {
                    state->add([&] {
                        state->texts.push_back(std::move(text));
                        state->isWanted = true;
                    });
                },
                [state = state_](std::string reason) {
                    state->add([&] { state->reasons.push_back(std::move(reason)); });
                }};
    }
    // Asks the socket for one message after another on a thread of its own, as the transport does.
    void read(std::weak_ptr<RelaySocket> socket) {
        reading_ = std::thread([state = state_, socket = std::move(socket)] {
            for (;;) {
                {
                    std::unique_lock lock(state->mutex);
                    state->changed.wait(lock, [&] {
                        return state->isOver || (state->isWanted && !state->isPaused);
                    });
                    if (state->isOver) return;
                    state->isWanted = false;
                }
                if (const auto open = socket.lock()) open->next();
            }
        });
    }
    void setPaused(bool isPaused) {
        change([&](State& state) { state.isPaused = isPaused; });
    }

    bool isConnected() {
        std::lock_guard lock(state_->mutex);
        return state_->isConnected;
    }
    std::size_t count() {
        std::lock_guard lock(state_->mutex);
        return state_->texts.size();
    }
    std::vector<std::string> texts() {
        std::lock_guard lock(state_->mutex);
        return state_->texts;
    }
    std::vector<std::string> reasons() {
        std::lock_guard lock(state_->mutex);
        return state_->reasons;
    }

private:
    struct State {
        template <typename Body>
        void add(Body body) {
            {
                std::lock_guard lock(mutex);
                body();
            }
            changed.notify_all();
        }

        std::mutex mutex;
        std::condition_variable changed;
        bool isConnected = false;
        bool isWanted = false;
        bool isPaused = false;
        bool isOver = false;
        std::vector<std::string> texts;
        std::vector<std::string> reasons;
    };

    template <typename Body>
    void change(Body body) {
        state_->add([&] { body(*state_); });
    }

    const std::shared_ptr<State> state_ = std::make_shared<State>();
    std::thread reading_;
};

struct Connected {
    MemoryRelay relay;
    LoopbackRelay loopback{relay};
    Report report;
    std::shared_ptr<RelaySocket> socket;

    // Opens the socket and has it ask for events, so that relay.say reaches it.
    bool open() {
        socket = winHttpRelaySockets()(loopback.url(), report.events());
        report.read(socket);
        if (!eventually([&] { return report.isConnected(); })) return false;
        socket->send("[\"REQ\",\"kannu\"]");
        return eventually([&] { return report.count() == 1; });
    }
};

TEST(WinHttpRelaySocket, aRoomWorksOverWebSocketsAndComesBackAfterADrop) {
    MemoryRelay relay;
    LoopbackRelay loopback(relay);
    RelayGuestRoomTransport sender({loopback.url()}, winHttpRelaySockets(), quick());
    RelayGuestRoomTransport receiver({loopback.url()}, winHttpRelaySockets(), quick());
    Heard heard;
    sender.open(roomId, [](const GuestRoomEvent&) {});
    receiver.open(roomId, heard.feed());
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 2; }));
    const GuestRoomEvent first = eventOf(1);
    sender.send(first);
    ASSERT_TRUE(eventually([&] { return heard.ids() == std::vector<std::string>{first.id}; }));

    relay.dropAll();
    ASSERT_TRUE(eventually([&] { return relay.connections() == 4 && relay.subscribers() == 2; }));
    const GuestRoomEvent second = eventOf(2);
    sender.send(second);
    EXPECT_TRUE(eventually(
        [&] { return heard.ids() == std::vector<std::string>{first.id, second.id}; }));

    receiver.close();
    EXPECT_TRUE(eventually([&] { return relay.subscribers() == 1; }));
}

TEST(WinHttpRelaySocket, aMessageInPiecesArrivesWhole) {
    Connected device;
    device.loopback.setFrameSize(1000);
    ASSERT_TRUE(device.open());
    std::string text;
    while (text.size() < 200000) text += "\xc3\xa4 " + std::to_string(text.size()) + " ";
    device.relay.say(text);
    ASSERT_TRUE(eventually([&] { return device.report.count() == 2; }));
    EXPECT_EQ(device.report.texts().back(), text);
}

// WinHTTP may hand over a piece before the call that asks for it returns.
TEST(WinHttpRelaySocket, aMessageInVeryManyPiecesArrivesWhole) {
    Connected device;
    device.loopback.setFrameSize(1);
    ASSERT_TRUE(device.open());
    std::string text;
    while (text.size() < 100000) text += std::to_string(text.size()) + " ";
    device.relay.say(text);
    ASSERT_TRUE(eventually([&] { return device.report.count() == 2; }, 60s));
    EXPECT_EQ(device.report.texts().back(), text);
}

TEST(WinHttpRelaySocket, aRelayIsLeftWaitingWhileNobodyAsksForMore) {
    Connected device;
    ASSERT_TRUE(device.open());
    device.report.setPaused(true);
    const std::size_t count = 64;
    std::atomic<bool> isSent = false;
    std::thread flooding([&] {
        for (std::size_t i = 0; i < count; ++i) device.relay.say(std::string(1000000, 'a'));
        isSent = true;
    });
    std::this_thread::sleep_for(1s);
    EXPECT_FALSE(isSent);
    // The next message was asked for before the pause.
    EXPECT_LE(device.report.count(), 2u);
    device.report.setPaused(false);
    EXPECT_TRUE(eventually([&] { return device.report.count() == 1 + count; }, 60s));
    device.socket->cancel();
    flooding.join();
}

TEST(WinHttpRelaySocket, aBurstArrivesInOrderAndIsSentInOrder) {
    Connected device;
    ASSERT_TRUE(device.open());
    const int count = 5000;
    for (int i = 0; i < count; ++i) device.relay.say("[" + std::to_string(i) + "]");
    ASSERT_TRUE(eventually([&] { return device.report.count() == 1 + count; }));
    const auto texts = device.report.texts();
    for (int i = 0; i < count; ++i) ASSERT_EQ(texts[1 + i], "[" + std::to_string(i) + "]");

    std::vector<std::string> answers;
    for (unsigned i = 0; i < 200; ++i) {
        const GuestRoomEvent event = eventOf(i + 1);
        device.socket->send(event.frame());
        answers.push_back("[\"OK\",\"" + event.id + "\",true,\"\"]");
    }
    ASSERT_TRUE(eventually([&] { return device.report.count() == 1 + count + 400; }));
    std::vector<std::string> taken;
    for (const auto& text : device.report.texts())
        if (text.starts_with("[\"OK\"")) taken.push_back(text);
    EXPECT_EQ(taken, answers);
}

TEST(WinHttpRelaySocket, aMessageOverOneMegabyteEndsTheConnection) {
    Connected device;
    ASSERT_TRUE(device.open());
    device.relay.say(std::string(1000000, 'a'));
    ASSERT_TRUE(eventually([&] { return device.report.count() == 2; }));
    device.relay.say(std::string(1100000, 'a'));
    ASSERT_TRUE(eventually([&] { return !device.report.reasons().empty(); }));
    EXPECT_EQ(device.report.reasons(),
              std::vector<std::string>{"it sent a message over 1 MB"});
    EXPECT_EQ(device.report.count(), 2u);
}

TEST(WinHttpRelaySocket, anAnswerThatOpensNoWebSocketEndsItAndIsNotFollowed) {
    MemoryRelay relay;
    LoopbackRelay elsewhere(relay);
    LoopbackRelay loopback(relay);
    loopback.setAnswer("HTTP/1.1 302 Found\r\nLocation: http" + elsewhere.url().substr(2) +
                       "/\r\nConnection: close\r\nContent-Length: 0\r\n\r\n");
    Report moved;
    const auto first = winHttpRelaySockets()(loopback.url(), moved.events());
    ASSERT_TRUE(eventually([&] { return !moved.reasons().empty(); }));
    EXPECT_EQ(moved.reasons().front(), "it answered with HTTP status 302");
    EXPECT_FALSE(moved.isConnected());
    EXPECT_EQ(elsewhere.accepted(), 0);

    loopback.setAnswer("HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Negotiate\r\n"
                       "Connection: close\r\nContent-Length: 0\r\n\r\n");
    const int before = loopback.accepted();
    Report asked;
    const auto second = winHttpRelaySockets()(loopback.url(), asked.events());
    ASSERT_TRUE(eventually([&] { return !asked.reasons().empty(); }));
    EXPECT_EQ(asked.reasons().front(), "it answered with HTTP status 401");
    EXPECT_EQ(loopback.accepted(), before + 1);
}

// Over wss:// the server is one that never answers the TLS handshake.
TEST(WinHttpRelaySocket, aServerThatNeverAnswersIsGivenUpAndTriedAgain) {
    for (const std::string scheme : {"ws", "wss"}) {
        MemoryRelay relay;
        LoopbackRelay loopback(relay);
        loopback.setAnswer("");
        auto timing = quick();
        timing.openTimeout = 500ms;
        RelayGuestRoomTransport transport({loopback.url(scheme)}, winHttpRelaySockets(), timing);
        transport.open(roomId, [](const GuestRoomEvent&) {});
        ASSERT_TRUE(eventually([&] { return loopback.accepted() == 1; })) << scheme;
        EXPECT_EQ(loopback.ended(), 0) << scheme;
        EXPECT_TRUE(eventually([&] { return loopback.accepted() >= 2; })) << scheme;
        // WinHTTP keeps the one given up in a TLS handshake for its own 10 seconds.
        EXPECT_TRUE(eventually([&] { return loopback.ended() >= 1; }, 30s)) << scheme;
    }
}

// With the times of the app, whose next ask comes after 30 seconds.
TEST(WinHttpRelaySocket, aConnectionSilentForLongerThanTheTimeToOpenStaysOpen) {
    MemoryRelay relay;
    LoopbackRelay loopback(relay);
    const RelayGuestRoomTransport::Timing timing;
    RelayGuestRoomTransport transport({loopback.url()}, winHttpRelaySockets(), timing);
    Heard heard;
    transport.open(roomId, heard.feed());
    ASSERT_TRUE(eventually([&] { return relay.subscribers() == 1; }));
    std::this_thread::sleep_for(timing.openTimeout + 5s);
    EXPECT_EQ(relay.asks(), 1);
    const GuestRoomEvent event = eventOf(1);
    relay.hand(event);
    EXPECT_TRUE(eventually([&] { return heard.ids() == std::vector<std::string>{event.id}; }));
    EXPECT_EQ(loopback.accepted(), 1);
}

TEST(WinHttpRelaySocket, anAddressNobodyAnswersAtFailsTheSendWithoutTheTimeout) {
    std::string closed;
    {
        MemoryRelay relay;
        closed = LoopbackRelay(relay).url();
    }
    auto timing = quick();
    timing.takeTimeout = timing.openTimeout = 30s;
    RelayGuestRoomTransport transport({closed}, winHttpRelaySockets(), timing);
    transport.open(roomId, [](const GuestRoomEvent&) {});
    EXPECT_LT(timed([&] { EXPECT_TRUE(failsUnreachable(transport, eventOf(1))); }), 12s);
}

TEST(WinHttpRelaySocket, onlyRelayAddressesAreOpened) {
    for (const std::string url : {"", "http://127.0.0.1/", "relay.example", "ws://"}) {
        Report report;
        const auto socket = winHttpRelaySockets()(url, report.events());
        EXPECT_TRUE(eventually([&] { return report.reasons().size() == 1; })) << url;
        EXPECT_FALSE(report.isConnected());
    }
}

TEST(WinHttpRelaySocket, aCookieOfTheRelayIsNotKept) {
    MemoryRelay relay;
    LoopbackRelay loopback(relay);
    for (int i = 1; i <= 2; ++i) {
        Report report;
        const auto socket = winHttpRelaySockets()(loopback.url(), report.events());
        ASSERT_TRUE(eventually([&] { return report.isConnected(); }));
        EXPECT_EQ(loopback.accepted(), i);
        EXPECT_TRUE(loopback.request().starts_with("GET / HTTP/1.1\r\n"));
        EXPECT_EQ(loopback.request().find("Cookie:"), std::string::npos);
        socket->cancel();
    }
}

// localhost is ::1 as well, where nobody listens.
TEST(WinHttpRelaySocket, aRelayIsReachedAtItsSecondAddress) {
    MemoryRelay relay;
    LoopbackRelay loopback(relay);
    Report report;
    const auto socket =
        winHttpRelaySockets()("ws://localhost" + loopback.url().substr(14), report.events());
    EXPECT_TRUE(eventually([&] { return report.isConnected(); }));
    socket->cancel();
}

// A server that speaks no TLS cannot stand for one whose certificate is wrong. It shows that
// wss:// never falls back to an open connection.
TEST(WinHttpRelaySocket, aSecureAddressIsNeverReachedInTheOpen) {
    MemoryRelay relay;
    LoopbackRelay loopback(relay);
    Report report;
    const auto socket = winHttpRelaySockets()(loopback.url("wss"), report.events());
    // How a TLS handshake begins, where a request in the open would say GET.
    ASSERT_TRUE(eventually([&] { return loopback.request().size() >= 3; }));
    EXPECT_EQ(loopback.request().substr(0, 2), "\x16\x03");
    std::this_thread::sleep_for(500ms);
    EXPECT_FALSE(report.isConnected());
    EXPECT_EQ(relay.connections(), 0);
    socket->cancel();
}

TEST(WinHttpRelaySocket, aCancelledSocketSaysNothingMoreAndIsFreed) {
    Connected device;
    ASSERT_TRUE(device.open());
    const std::weak_ptr<RelaySocket> opened = device.socket;
    device.socket->cancel();
    device.socket.reset();
    EXPECT_TRUE(eventually([&] { return opened.expired(); }));
    EXPECT_TRUE(eventually([&] { return device.relay.subscribers() == 0; }));
    EXPECT_TRUE(device.report.reasons().empty());

    device.loopback.setAnswer("");
    std::weak_ptr<RelaySocket> opening;
    {
        const auto socket = winHttpRelaySockets()(device.loopback.url(), device.report.events());
        opening = socket;
        socket->cancel();
    }
    EXPECT_TRUE(eventually([&] { return opening.expired(); }));
    EXPECT_TRUE(device.report.reasons().empty());
}

}  // namespace
}  // namespace kannu::win
