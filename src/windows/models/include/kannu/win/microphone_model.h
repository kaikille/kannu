#pragma once

#include <functional>
#include <memory>

#include "kannu/call_engine.h"
#include "kannu/microphone_test.h"
#include "kannu/win/view_model.h"

namespace kannu::win {

// How loud the microphone is while the menu with its choices is open, and the test in which a person
// hears it as the others would. error says why a test did not start or ended by itself. The rules
// are kannu_core's MicrophoneTest.
class MicrophoneModel final : public ViewModel {
public:
    using Phase = MicrophoneTest::Phase;

    MicrophoneModel(Dispatcher& dispatcher, MicrophoneTest::MakeEngine makeEngine,
                    std::shared_ptr<CallChoices> choices, MicrophoneTest::Timing timing = {});

    // In decibels below the loudest there is, as CallChoices' quietest, and whether the sound goes
    // out, or would outside a test. Without a loudness while the microphone is not open.
    const MicrophoneLevel& level() const { return level_; }
    Phase test() const { return state_.phase; }
    // Whether the microphone gives no sound at all.
    bool isSilent() const { return state_.isSilent; }

    void startTest();
    void stopTest() { test_.stop(); }
    // While the menu is open. Closing it ends the test.
    void setShown(bool isShown);
    // Of the room this device is in, empty in none. It is asked while no test runs.
    void setRoom(std::function<MicrophoneLevel()> level);

    // Apart from changed, since it comes all the while.
    Signal<> levelChanged;

private:
    void install(const MicrophoneTest::State& state);
    void follow();
    void look();
    void lookLater();

    MicrophoneTest test_;
    MicrophoneTest::State state_;
    std::unique_ptr<Subscription> changes_;
    std::function<MicrophoneLevel()> room_;
    MicrophoneLevel level_;
    bool isShown_ = false;
    bool isFollowing_ = false;
    bool isLookDue_ = false;
};

}  // namespace kannu::win
