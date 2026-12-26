#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

#include "kannu/call_choices.h"
#include "kannu/call_engine.h"
#include "kannu/chat_service.h"
#include "kannu/listeners.h"
#include "kannu/models.h"

namespace kannu {

// Lets a person hear their microphone as the others in a call would: it keeps what they say and
// plays it to them once they pause. src/docs/design.md, Testing the microphone, has the rules. It
// runs an engine of its own with two links to itself, beside a call too, which is silent meanwhile.
class MicrophoneTest {
public:
    enum class Phase { off, starting, waiting, keeping, playing };

    struct State {
        Phase phase = Phase::off;
        // Whether the microphone has given nothing but digital silence for a while.
        bool isSilent = false;
        // Why the last test did not start or ended, where it was no one's wish.
        std::optional<Error> failure;

        bool operator==(const State&) const = default;
    };

    struct Timing {
        std::chrono::milliseconds look{50};
        std::chrono::milliseconds silentAfter{3000};
        std::chrono::milliseconds longest{5 * 60 * 1000};
    };

    // An engine that reaches no other device, on the thread of the test.
    using MakeEngine = std::function<std::unique_ptr<CallEngine>()>;

    // choices are those of the calls.
    MicrophoneTest(MakeEngine makeEngine, std::shared_ptr<CallChoices> choices)
        : MicrophoneTest(std::move(makeEngine), std::move(choices), Timing{}) {}
    MicrophoneTest(MakeEngine makeEngine, std::shared_ptr<CallChoices> choices, Timing timing);
    // Waits until the microphone is closed.
    ~MicrophoneTest();

    MicrophoneTest(const MicrophoneTest&) = delete;
    MicrophoneTest& operator=(const MicrophoneTest&) = delete;

    // Neither blocks. A test that runs goes on, and one that ended leaves the call as it was.
    void start();
    void stop();

    State state();
    MicrophoneLevel microphone();
    // Every change, on the thread that made it.
    std::unique_ptr<Subscription> changes(std::function<void(const State&)> onChange) {
        return listeners_->add(std::move(onChange));
    }

private:
    // The loudness from which on a sound is digital silence, which no microphone that is on gives.
    static constexpr int silence = 120;

    void run();
    void test(int turn);
    void follow(CallEngine& engine);
    // Takes nothing once that test was stopped.
    void tell(int turn, State state);

    const MakeEngine makeEngine_;
    const std::shared_ptr<CallChoices> choices_;
    const Timing timing_;
    const std::shared_ptr<Listeners<State>> listeners_ = std::make_shared<Listeners<State>>();
    std::mutex mutex_;
    std::condition_variable changed_;
    bool isWanted_ = false;
    // Which test it is, so that one that ends does not end the next.
    int turn_ = 0;
    bool isEnding_ = false;
    State state_;
    MicrophoneLevel level_;
    std::thread thread_;
};

}  // namespace kannu
