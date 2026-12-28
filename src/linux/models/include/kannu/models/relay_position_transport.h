#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "kannu/position_transport.h"

class QThread;

namespace kannu::models {

// The times RelayPositionTransport waits, apart so that a test can shorten them.
struct RelayPositionTiming {
    std::chrono::milliseconds sendLimit = PositionTransport::sendLimit;
    // Doubled after each connection that brought nothing, up to longestRetryDelay.
    std::chrono::milliseconds retryDelay{2000};
    std::chrono::milliseconds longestRetryDelay{30000};
    // A connection that has not answered one ping by the next is dropped.
    std::chrono::milliseconds pingInterval{30000};
};

// The positions over Nostr relays: one connection to each relay, open only while someone's
// position is asked for or an event waits to be taken, and never signed in. The sockets live on a
// thread of the transport's own, and onEvent runs there.
class RelayPositionTransport final : public PositionTransport {
public:
    using Timing = RelayPositionTiming;

    explicit RelayPositionTransport(std::vector<std::string> relays, Timing timing = Timing());
    ~RelayPositionTransport() override;

    RelayPositionTransport(const RelayPositionTransport&) = delete;
    RelayPositionTransport& operator=(const RelayPositionTransport&) = delete;

    // Each drop, and whether an event was taken, without its id or key. Called on the transport's
    // thread.
    void setLog(std::function<void(const std::string&)> log);

    void send(const PositionEvent& event, Reach reach) override;
    void subscribe(const std::vector<std::string>& authors,
                   std::function<void(const PositionEvent&)> onEvent) override;
    void close() override;

private:
    class Worker;

    // Runs body on the transport's thread and waits for it.
    void onWorker(std::function<void()> body);

    std::unique_ptr<QThread> thread_;
    Worker* worker_ = nullptr;
};

}  // namespace kannu::models
