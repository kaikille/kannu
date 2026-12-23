#pragma once

#include <functional>
#include <memory>
#include <string>

namespace kannu::win {

// One WebSocket to a relay, under RelayGuestRoomTransport, so that its tests need no network.
class RelaySocket {
public:
    // Called on any thread. One already on its way may still come after cancel or onClosed.
    struct Events {
        std::function<void()> onConnected;
        // A whole text message, one for each next().
        std::function<void(std::string text)> onText;
        // The connection could not be opened or has ended, and why, for the log. Called once.
        std::function<void(std::string reason)> onClosed;
    };

    virtual ~RelaySocket() = default;
    // Sends a text message after those before it, without waiting. Called once connected.
    virtual void send(std::string text) = 0;
    // Asks for one more text message. Until then the relay is left waiting, so that what one sends
    // without end stays with it. Called once connected, and again only after onText.
    virtual void next() = 0;
    // Ends the connection.
    virtual void cancel() = 0;
};

// Opens a WebSocket to a ws:// or wss:// address. How long it may take is the caller's to limit,
// with cancel.
using RelaySocketFactory = std::function<std::shared_ptr<RelaySocket>(const std::string& url,
                                                                      RelaySocket::Events events)>;

}  // namespace kannu::win
