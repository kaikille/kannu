#pragma once

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "kannu/call_engine.h"
#include "kannu/listeners.h"

namespace kannu::test {

// A call engine that connects nothing and records what it was asked. Its descriptions are
// "offer:" and "answer:" followed by the engine's name for the link. A share starts at once
// unless a failure is set, and pictures arrive only when a test hands them over.
class FakeCallEngine final : public CallEngine {
public:
    void setStartFailure(std::optional<Error> failure) {
        std::lock_guard lock(mutex_);
        startFailure_ = std::move(failure);
    }
    // Run inside start and stop on the calling thread, before they answer.
    void onStart(std::function<void()> during) {
        std::lock_guard lock(mutex_);
        duringStart_ = std::move(during);
    }
    void onStop(std::function<void()> during) {
        std::lock_guard lock(mutex_);
        duringStop_ = std::move(during);
    }
    void setCanShareScreen(bool can) {
        std::lock_guard lock(mutex_);
        canShareScreen_ = can;
    }
    // What the next startScreenShare throws, as a cancelled picker does.
    void setShareFailure(std::optional<Error> failure) {
        std::lock_guard lock(mutex_);
        shareFailure_ = std::move(failure);
    }

    // Reports a link's state as WebRTC would, on the calling thread.
    void report(CallLinkState state, const std::string& link) { feeds_->deliver({link, state}); }
    int openFeeds() { return feeds_->count(); }
    int openScreenFeeds() { return screenFeeds_->count(); }
    // Reports pictures of a link's screen beginning or stopping, on the calling thread.
    void reportScreen(bool isOn, const std::string& link) {
        screenFeeds_->deliver({CallScreenUpdate::Kind::screen, link, isOn});
    }
    // Ends this device's share as a source that ended by itself would.
    void endShare() {
        {
            std::lock_guard lock(mutex_);
            isSharing_ = false;
        }
        screenFeeds_->deliver({CallScreenUpdate::Kind::shareEnded, "", false});
    }
    // Hands a picture to whoever reads the link's screen, and to a reader that comes later.
    void sendPicture(const ScreenFrame& frame, const std::string& link) {
        std::shared_ptr<Listeners<ScreenFrame>> readers;
        {
            std::lock_guard lock(mutex_);
            newest_[link] = frame;
            readers = pictureFeed(link);
        }
        readers->deliver(frame);
    }
    // What the looks at a link's sound find, one more packet and one more sign at each unless they
    // have stopped, and at this device's own.
    void setLoudness(std::optional<int> loudness, const std::string& link) {
        std::lock_guard lock(mutex_);
        sounds_[link].loudness = loudness;
    }
    void setArrives(bool packets, bool signs, const std::string& link) {
        std::lock_guard lock(mutex_);
        arrives_[link] = {packets, signs};
    }
    // What this device's own microphone hears, all of which goes out unless told otherwise.
    void setOwnLoudness(std::optional<int> loudness, bool isSending = true) {
        std::lock_guard lock(mutex_);
        microphone_ = {loudness, isSending};
    }
    void setSayBack(SayBack state) {
        std::lock_guard lock(mutex_);
        sayBackState_ = state;
    }
    // How often a sound was looked at, this device's own included.
    int looks() { return locked(looks_); }
    int shareStartCount() { return locked(shareStartCount_); }
    int shareStopCount() { return locked(shareStopCount_); }
    ShareSettings shareSettings() { return locked(shareSettings_); }
    bool isSharing() { return locked(isSharing_); }
    int pictureReaders(const std::string& link) {
        std::shared_ptr<Listeners<ScreenFrame>> readers;
        {
            std::lock_guard lock(mutex_);
            readers = pictureFeed(link);
        }
        return readers->count();
    }

    int startCount() { return locked(startCount_); }
    int stopCount() { return locked(stopCount_); }
    bool isMuted() { return locked(isMuted_); }
    // Whether a link plays its incoming sound: true until setPlaying says otherwise.
    bool isPlaying(const std::string& link) {
        std::lock_guard lock(mutex_);
        auto found = playing_.find(link);
        return found == playing_.end() || found->second;
    }
    // The percent a link was last told to play at, 100 until setVolume says otherwise.
    int volume(const std::string& link) {
        std::lock_guard lock(mutex_);
        const auto found = volumes_.find(link);
        return found == volumes_.end() ? 100 : found->second;
    }
    bool isTalking() { return locked(isTalking_); }
    // How long after the last setTalking(false) sound still goes out.
    std::chrono::milliseconds talkingDelay() { return locked(talkingDelay_); }
    CallSending sending() { return locked(sending_); }
    bool suppressesNoise() { return locked(suppressesNoise_); }
    std::vector<std::string> saidBack() { return locked(saidBack_); }
    std::vector<CallChime> chimes() { return locked(chimes_); }
    std::vector<std::string> offered() { return locked(offered_); }
    std::vector<std::pair<std::string, std::string>> answered() { return locked(answered_); }
    std::vector<std::pair<std::string, std::string>> accepted() { return locked(accepted_); }
    std::vector<std::string> closed() { return locked(closed_); }

    void start() override {
        if (const auto during = locked(duringStart_)) during();
        std::lock_guard lock(mutex_);
        if (startFailure_) throw *startFailure_;
        ++startCount_;
        // Its microphone is a new one, heard until setMuted says otherwise.
        isMuted_ = false;
        isOn_ = true;
    }
    void stop() override {
        if (const auto during = locked(duringStop_)) during();
        std::lock_guard lock(mutex_);
        ++stopCount_;
        isOn_ = false;
        isSharing_ = false;
    }
    void setMuted(bool muted) override {
        std::lock_guard lock(mutex_);
        if (isOn_) isMuted_ = muted;
    }
    void setPlaying(bool playing, const std::string& link) override {
        std::lock_guard lock(mutex_);
        playing_[link] = playing;
    }
    void setVolume(int percent, const std::string& link) override {
        std::lock_guard lock(mutex_);
        volumes_[link] = percent;
    }
    void setTalking(bool isTalking, std::chrono::milliseconds delay) override {
        std::lock_guard lock(mutex_);
        isTalking_ = isTalking;
        talkingDelay_ = delay;
    }
    void setSending(const CallSending& sending) override {
        std::lock_guard lock(mutex_);
        sending_ = sending;
    }
    void setNoiseSuppression(bool isOn) override {
        std::lock_guard lock(mutex_);
        suppressesNoise_ = isOn;
    }
    void play(CallChime chime) override {
        std::lock_guard lock(mutex_);
        chimes_.push_back(chime);
    }
    std::optional<CallSound> sound(const std::string& link) override {
        std::lock_guard lock(mutex_);
        ++looks_;
        const auto found = sounds_.find(link);
        if (found == sounds_.end()) return std::nullopt;
        const auto [packets, signs] = arrives_.try_emplace(link, true, true).first->second;
        found->second.packets += packets;
        found->second.signs += signs;
        return found->second;
    }
    std::optional<LinkRoute> route(const std::string&) override { return LinkRoute::turn; }
    MicrophoneLevel microphone() override {
        std::lock_guard lock(mutex_);
        ++looks_;
        return microphone_;
    }
    void sayBack(const std::string& link) override {
        std::lock_guard lock(mutex_);
        saidBack_.push_back(link);
    }
    SayBack sayBackState() override { return locked(sayBackState_); }
    std::string offer(const std::string& link) override {
        std::lock_guard lock(mutex_);
        offered_.push_back(link);
        return "offer:" + link;
    }
    std::string answer(const std::string& link, const std::string& offer) override {
        std::lock_guard lock(mutex_);
        answered_.emplace_back(link, offer);
        return "answer:" + link;
    }
    void accept(const std::string& answer, const std::string& link) override {
        std::lock_guard lock(mutex_);
        accepted_.emplace_back(link, answer);
    }
    void close(const std::string& link) override {
        std::lock_guard lock(mutex_);
        closed_.push_back(link);
    }
    std::unique_ptr<Subscription> updates(
        std::function<void(const CallLinkUpdate&)> onUpdate) override {
        return feeds_->add(std::move(onUpdate));
    }
    bool canShareScreen() override { return locked(canShareScreen_); }
    bool startScreenShare() override {
        std::lock_guard lock(mutex_);
        ++shareStartCount_;
        if (shareFailure_) throw *std::exchange(shareFailure_, std::nullopt);
        isSharing_ = true;
        return true;
    }
    void stopScreenShare() override {
        std::lock_guard lock(mutex_);
        ++shareStopCount_;
        isSharing_ = false;
    }
    void setShareSettings(const ShareSettings& settings) override {
        std::lock_guard lock(mutex_);
        shareSettings_ = settings;
    }
    std::unique_ptr<Subscription> screenUpdates(
        std::function<void(const CallScreenUpdate&)> onUpdate) override {
        return screenFeeds_->add(std::move(onUpdate));
    }
    std::unique_ptr<Subscription> screenFrames(
        const std::string& link, std::function<void(const ScreenFrame&)> onFrame) override {
        std::shared_ptr<Listeners<ScreenFrame>> readers;
        std::optional<ScreenFrame> newest;
        {
            std::lock_guard lock(mutex_);
            readers = pictureFeed(link);
            if (auto found = newest_.find(link); found != newest_.end()) newest = found->second;
        }
        if (newest) onFrame(*newest);
        return readers->add(std::move(onFrame));
    }

private:
    template <typename Value>
    Value locked(const Value& value) {
        std::lock_guard lock(mutex_);
        return value;
    }

    // Called with the mutex held.
    std::shared_ptr<Listeners<ScreenFrame>> pictureFeed(const std::string& link) {
        auto& feed = pictureFeeds_[link];
        if (!feed) feed = std::make_shared<Listeners<ScreenFrame>>();
        return feed;
    }

    std::mutex mutex_;
    std::optional<Error> startFailure_;
    std::function<void()> duringStart_;
    std::function<void()> duringStop_;
    int startCount_ = 0;
    int stopCount_ = 0;
    bool isOn_ = false;
    bool isMuted_ = false;
    std::map<std::string, bool> playing_;
    std::map<std::string, int> volumes_;
    bool isTalking_ = true;
    std::chrono::milliseconds talkingDelay_{};
    CallSending sending_;
    bool suppressesNoise_ = true;
    std::vector<CallChime> chimes_;
    std::map<std::string, CallSound> sounds_;
    std::map<std::string, std::pair<bool, bool>> arrives_;
    MicrophoneLevel microphone_;
    std::vector<std::string> saidBack_;
    SayBack sayBackState_ = SayBack::waiting;
    int looks_ = 0;
    std::vector<std::string> offered_;
    std::vector<std::pair<std::string, std::string>> answered_;
    std::vector<std::pair<std::string, std::string>> accepted_;
    std::vector<std::string> closed_;
    bool canShareScreen_ = true;
    std::optional<Error> shareFailure_;
    int shareStartCount_ = 0;
    int shareStopCount_ = 0;
    ShareSettings shareSettings_;
    bool isSharing_ = false;
    std::map<std::string, ScreenFrame> newest_;
    std::map<std::string, std::shared_ptr<Listeners<ScreenFrame>>> pictureFeeds_;
    std::shared_ptr<Listeners<CallLinkUpdate>> feeds_ =
        std::make_shared<Listeners<CallLinkUpdate>>();
    std::shared_ptr<Listeners<CallScreenUpdate>> screenFeeds_ =
        std::make_shared<Listeners<CallScreenUpdate>>();
};

}  // namespace kannu::test
