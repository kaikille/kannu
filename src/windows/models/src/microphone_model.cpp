#include "kannu/win/microphone_model.h"

#include <chrono>
#include <utility>

namespace kannu::win {

MicrophoneModel::MicrophoneModel(Dispatcher& dispatcher, MicrophoneTest::MakeEngine makeEngine,
                                 std::shared_ptr<CallChoices> choices,
                                 MicrophoneTest::Timing timing)
    : ViewModel(dispatcher), test_(std::move(makeEngine), std::move(choices), timing) {
    changes_ = test_.changes([this, post = poster()](const MicrophoneTest::State&) {
        post([this] { install(test_.state()); });
    });
}

void MicrophoneModel::startTest() {
    clearError();
    // So that the same failure is news once more.
    state_.failure.reset();
    test_.start();
}

void MicrophoneModel::setShown(bool isShown) {
    if (std::exchange(isShown_, isShown) == isShown) return;
    if (!isShown) {
        stopTest();
        clearError();
    }
    follow();
}

void MicrophoneModel::setRoom(std::function<MicrophoneLevel()> level) {
    room_ = std::move(level);
    follow();
}

void MicrophoneModel::install(const MicrophoneTest::State& state) {
    if (state == state_) return;
    const bool hasFailed = state.failure && state.failure != state_.failure;
    state_ = state;
    follow();
    changed();
    if (hasFailed) fail(*state.failure);
}

void MicrophoneModel::follow() {
    isFollowing_ = isShown_ && (room_ || state_.phase != Phase::off);
    look();
    lookLater();
}

void MicrophoneModel::look() {
    MicrophoneLevel level;
    if (isFollowing_) level = state_.phase != Phase::off ? test_.microphone() : room_();
    if (std::exchange(level_, level) != level) levelChanged();
}

void MicrophoneModel::lookLater() {
    if (!isFollowing_ || std::exchange(isLookDue_, true)) return;
    after(std::chrono::milliseconds(50), [this] {
        isLookDue_ = false;
        if (!isFollowing_) return;
        look();
        lookLater();
    });
}

}  // namespace kannu::win
