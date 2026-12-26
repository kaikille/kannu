#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>

#include "kannu_webrtc.h"
#include "speech_finder.h"

namespace kannu_webrtc {

// Keeps what a person says, as it arrives on a link of the device to itself, and plays it to them
// once they pause. src/docs/design.md, Testing the microphone, says why not at once.
class SayBack {
public:
    // The next 10 ms that arrived.
    void hear(const Sound& sound) {
        std::lock_guard lock(mutex_);
        if (state_ == KANNU_CALL_SAY_BACK_PLAYING) {
            // No speaker asks for it.
            if (++unasked_ > piecesUnasked) begin(0);
            return;
        }
        if (deaf_ > 0) {
            --deaf_;
            return;
        }
        if (sound.rate != rate_) begin(0);
        rate_ = sound.rate;
        const size_t piece = sound.length();
        for (size_t i = 0; i < piece; ++i) kept_.push_back(sound.samples[i * sound.channels]);
        const bool isSpeech = finder_.isSpeech(sound, held_.isOn());
        const bool isLoud = finder_.loudness(sound) <= loudAsSpeech;
        const bool isSaying = held_.next(isSpeech || isLoud);
        if (state_ == KANNU_CALL_SAY_BACK_WAITING) {
            if (isSaying)
                state_ = KANNU_CALL_SAY_BACK_KEEPING;
            else if (kept_.size() > piecesBefore * piece)
                kept_.erase(kept_.begin(), kept_.end() - ptrdiff_t(piecesBefore * piece));
        } else if (!isSaying || kept_.size() >= piecesAtMost * piece) {
            // Of the pause that ended it, a little is played.
            if (!isSaying) kept_.resize(kept_.size() - size_t(piecesPause - piecesAfter) * piece);
            unasked_ = 0;
            state_ = KANNU_CALL_SAY_BACK_PLAYING;
        }
    }

    // The next sound of one channel to play, in the numbers it came in. False where there is none.
    bool read(float* samples, size_t count, int rate) {
        std::lock_guard lock(mutex_);
        if (state_ != KANNU_CALL_SAY_BACK_PLAYING || rate != rate_) return false;
        unasked_ = 0;
        for (size_t i = 0; i < count; ++i) {
            samples[i] = kept_.empty() ? 0 : float(kept_.front());
            if (!kept_.empty()) kept_.pop_front();
        }
        if (kept_.empty()) begin(piecesDeaf);
        return true;
    }

    KannuCallSayBack state() const { return state_; }

    // Drops what is kept.
    void end() {
        std::lock_guard lock(mutex_);
        begin(0);
    }

private:
    // Of 10 ms each.
    static constexpr size_t piecesBefore = 50;
    static constexpr int piecesPause = 100;
    static constexpr int piecesAfter = 30;
    static constexpr size_t piecesAtMost = 1000;
    static constexpr int piecesUnasked = 200;
    // What arrives in this time after the playing is the end of it, heard by the microphone.
    static constexpr int piecesDeaf = 50;
    // As loud as what shows as speaking, in decibels below the loudest there is.
    static constexpr int loudAsSpeech = 45;

    void begin(int deaf) {
        kept_.clear();
        held_.end();
        finder_.forget();
        deaf_ = deaf;
        state_ = KANNU_CALL_SAY_BACK_WAITING;
    }

    std::mutex mutex_;
    std::atomic<KannuCallSayBack> state_{KANNU_CALL_SAY_BACK_WAITING};
    std::deque<int16_t> kept_;
    SpeechFinder finder_;
    Holding held_{piecesPause};
    int rate_ = 0;
    int unasked_ = 0;
    int deaf_ = 0;
};

}  // namespace kannu_webrtc
