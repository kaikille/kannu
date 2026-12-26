#include "kannu/microphone_test.h"

#include <exception>
#include <utility>

namespace kannu {

namespace {

// The link that sends the microphone's sound, and the one it arrives on.
const std::string sender = "microphone-test-out";
const std::string receiver = "microphone-test-in";

MicrophoneTest::Phase phaseOf(SayBack state) {
    switch (state) {
        case SayBack::keeping: return MicrophoneTest::Phase::keeping;
        case SayBack::playing: return MicrophoneTest::Phase::playing;
        case SayBack::waiting: break;
    }
    return MicrophoneTest::Phase::waiting;
}

}  // namespace

MicrophoneTest::MicrophoneTest(MakeEngine makeEngine, std::shared_ptr<CallChoices> choices,
                               Timing timing)
    : makeEngine_(std::move(makeEngine)), choices_(std::move(choices)), timing_(timing) {}

MicrophoneTest::~MicrophoneTest() {
    {
        std::lock_guard lock(mutex_);
        isEnding_ = true;
        isWanted_ = false;
    }
    changed_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void MicrophoneTest::start() {
    {
        std::lock_guard lock(mutex_);
        if (std::exchange(isWanted_, true)) return;
        ++turn_;
        state_ = {Phase::starting, false, std::nullopt};
        if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
    }
    changed_.notify_all();
    listeners_->deliver(state());
}

void MicrophoneTest::stop() {
    {
        std::lock_guard lock(mutex_);
        if (!std::exchange(isWanted_, false)) return;
        state_ = {};
    }
    changed_.notify_all();
    listeners_->deliver(state());
}

MicrophoneTest::State MicrophoneTest::state() {
    std::lock_guard lock(mutex_);
    return state_;
}

MicrophoneLevel MicrophoneTest::microphone() {
    std::lock_guard lock(mutex_);
    return level_;
}

void MicrophoneTest::run() {
    std::unique_lock lock(mutex_);
    while (true) {
        changed_.wait(lock, [&] { return isWanted_ || isEnding_; });
        if (isEnding_) return;
        const int turn = turn_;
        lock.unlock();
        test(turn);
        lock.lock();
    }
}

void MicrophoneTest::test(int turn) {
    choices_->setTesting(true);
    std::optional<Error> failure;
    try {
        const auto engine = makeEngine_();
        follow(*engine);
        const auto choiceChanges =
            choices_->changes([&](const CallChoices::State&) { follow(*engine); });
        engine->start();
        const auto answer = engine->answer(receiver, engine->offer(sender));
        engine->setPlaying(false, sender);
        engine->sayBack(receiver);
        engine->accept(answer, sender);

        const auto began = std::chrono::steady_clock::now();
        auto heard = began;
        std::unique_lock lock(mutex_);
        const auto isDone = [&] { return !isWanted_ || turn_ != turn; };
        while (!isDone()) {
            lock.unlock();
            const auto now = std::chrono::steady_clock::now();
            const auto level = engine->microphone();
            if (level.loudness && *level.loudness < silence) heard = now;
            tell(turn, {phaseOf(engine->sayBackState()), now - heard >= timing_.silentAfter,
                        std::nullopt});
            lock.lock();
            level_ = level;
            if (now - began >= timing_.longest) break;
            changed_.wait_for(lock, timing_.look, isDone);
        }
        level_ = {};
        lock.unlock();
        engine->stop();
    } catch (const Error& error) {
        failure = error;
    } catch (const std::exception& error) {
        failure = Error(Error::Code::other, error.what());
    }
    choices_->setTesting(false);
    tell(turn, {Phase::off, false, std::move(failure)});
}

void MicrophoneTest::follow(CallEngine& engine) {
    const auto chosen = choices_->state();
    engine.setSending(chosen.sending());
    engine.setNoiseSuppression(chosen.suppressesNoise);
}

void MicrophoneTest::tell(int turn, State state) {
    {
        std::lock_guard lock(mutex_);
        if (!isWanted_ || turn_ != turn) return;
        if (state.phase == Phase::off) isWanted_ = false;
        if (state_ == state) return;
        state_ = state;
    }
    listeners_->deliver(state);
}

}  // namespace kannu
