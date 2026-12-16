#pragma once

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <optional>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "kannu/kannu_client.h"
#include "temporary_folder.h"

// What the relay tests share: the relays they use, accounts on them, a log of the stages and
// waiting for one.
namespace kannu::test {

using Clock = std::chrono::steady_clock;

inline std::vector<std::string> testRelays() {
    const char* list = std::getenv("KANNU_TEST_RELAYS");
    if (!list || !*list) return Configuration::defaultRelays();
    std::vector<std::string> relays;
    std::stringstream stream(list);
    for (std::string relay; std::getline(stream, relay, ',');)
        if (!relay.empty()) relays.push_back(relay);
    return relays;
}

inline Configuration configuration(const TemporaryFolder& folder, const std::string& name) {
    Configuration configuration = folder.configuration(name);
    configuration.relays = testRelays();
    configuration.inboxRelays = configuration.relays;
    configuration.discoveryRelays = configuration.relays;
    configuration.allowsLoopbackRelays = std::all_of(
        configuration.relays.begin(), configuration.relays.end(), Configuration::isOnThisDevice);
    return configuration;
}

class StageLog {
public:
    void stage(const std::string& text) const {
        const auto seconds =
            std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - start_).count();
        std::printf("[relay test +%llds] %s\n", static_cast<long long>(seconds), text.c_str());
        std::fflush(stdout);
    }

private:
    Clock::time_point start_ = Clock::now();
};

// The newest value a subscription delivered.
template <typename Value>
class Latest {
public:
    void set(Value value) {
        std::lock_guard lock(mutex_);
        value_ = std::move(value);
    }
    std::optional<Value> get() {
        std::lock_guard lock(mutex_);
        return value_;
    }

private:
    std::mutex mutex_;
    std::optional<Value> value_;
};

class Collected {
public:
    void add(const GroupEvent& event) {
        std::lock_guard lock(mutex_);
        events_.push_back(event);
    }
    std::vector<GroupEvent> values() {
        std::lock_guard lock(mutex_);
        return events_;
    }

private:
    std::mutex mutex_;
    std::vector<GroupEvent> events_;
};

struct TimedOut : std::runtime_error {
    explicit TimedOut(const std::string& stage)
        : std::runtime_error("timed out waiting until " + stage) {}
};

inline void waitUntil(const std::string& stage, const std::function<bool()>& condition,
               std::chrono::seconds limit = std::chrono::seconds(60)) {
    const auto deadline = Clock::now() + limit;
    while (!condition()) {
        if (Clock::now() > deadline) throw TimedOut(stage);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

inline std::string shortToken() {
    std::random_device device;
    char text[9];
    std::snprintf(text, sizeof text, "%08x", device());
    return text;
}


inline void published(const StageLog& log, KannuClient& client, const Account& account,
               const std::string& name) {
    static constexpr const char* names[] = {"initializing", "localReady", "publishing",
                                            "networkReady", "recoveryRequired"};
    AccountSetupState last = AccountSetupState::initializing;
    try {
        waitUntil(name + "'s account is published", [&] {
            const AccountSetupState state = client.setupState(account);
            if (state != last) log.stage(name + "'s account is " + names[int(state)]);
            last = state;
            return state == AccountSetupState::networkReady;
        });
    } catch (const TimedOut&) {
        throw TimedOut(name + "'s account is published; it stayed " + names[int(last)]);
    }
}

}  // namespace kannu::test
