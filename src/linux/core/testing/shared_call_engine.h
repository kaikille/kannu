#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "fake_call_engine.h"

namespace kannu::test {

// A fake engine for one that owns its engine, as a test of the microphone does, so that a test
// still sees the fake.
class SharedCallEngine final : public CallEngine {
public:
    explicit SharedCallEngine(std::shared_ptr<FakeCallEngine> engine) : engine_(std::move(engine)) {}

    void start() override { engine_->start(); }
    void stop() override { engine_->stop(); }
    void setMuted(bool muted) override { engine_->setMuted(muted); }
    void setPlaying(bool playing, const std::string& link) override {
        engine_->setPlaying(playing, link);
    }
    void setSending(const CallSending& sending) override { engine_->setSending(sending); }
    void setNoiseSuppression(bool isOn) override { engine_->setNoiseSuppression(isOn); }
    MicrophoneLevel microphone() override { return engine_->microphone(); }
    void sayBack(const std::string& link) override { engine_->sayBack(link); }
    SayBack sayBackState() override { return engine_->sayBackState(); }
    std::string offer(const std::string& link) override { return engine_->offer(link); }
    std::string answer(const std::string& link, const std::string& offer) override {
        return engine_->answer(link, offer);
    }
    void accept(const std::string& answer, const std::string& link) override {
        engine_->accept(answer, link);
    }
    void close(const std::string& link) override { engine_->close(link); }
    std::unique_ptr<Subscription> updates(
        std::function<void(const CallLinkUpdate&)> onUpdate) override {
        return engine_->updates(std::move(onUpdate));
    }
    bool canShareScreen() override { return false; }
    bool startScreenShare() override { return false; }
    void stopScreenShare() override {}
    void setShareSettings(const ShareSettings&) override {}
    std::unique_ptr<Subscription> screenUpdates(
        std::function<void(const CallScreenUpdate&)> onUpdate) override {
        return engine_->screenUpdates(std::move(onUpdate));
    }
    std::unique_ptr<Subscription> screenFrames(
        const std::string& link, std::function<void(const ScreenFrame&)> onFrame) override {
        return engine_->screenFrames(link, std::move(onFrame));
    }

private:
    const std::shared_ptr<FakeCallEngine> engine_;
};

}  // namespace kannu::test
