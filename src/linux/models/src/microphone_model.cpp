#include "kannu/models/microphone_model.h"

#include <utility>

#include "background.h"

namespace kannu::models {

static_assert(int(KannuEnums::MicrophoneTest::Playing) == int(MicrophoneTest::Phase::playing));

MicrophoneModel::MicrophoneModel(MicrophoneTest::MakeEngine makeEngine,
                                 std::shared_ptr<CallChoices> choices,
                                 MicrophoneTest::Timing timing, QObject* parent)
    : ViewModel(parent), test_(std::move(makeEngine), std::move(choices), timing) {
    nextLook_.setInterval(std::chrono::milliseconds(50));
    connect(&nextLook_, &QTimer::timeout, this, &MicrophoneModel::look);
    QPointer<QObject> guard(this);
    changes_ = test_.changes([this, guard](const MicrophoneTest::State&) {
        post(guard, [this] { install(test_.state()); });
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
    emit isShownChanged();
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
    emit testChanged();
    if (hasFailed) fail(*state.failure);
}

void MicrophoneModel::follow() {
    if (isShown_ && (room_ || state_.phase != MicrophoneTest::Phase::off))
        nextLook_.start();
    else
        nextLook_.stop();
    look();
}

void MicrophoneModel::look() {
    MicrophoneLevel level;
    if (nextLook_.isActive())
        level = state_.phase != MicrophoneTest::Phase::off ? test_.microphone() : room_();
    if (std::exchange(level_, level) != level) emit levelChanged();
}

}  // namespace kannu::models
