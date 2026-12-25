#pragma once

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>

#include "kannu_webrtc.h"

namespace kannu_webrtc {

// The short sounds of a call: two notes, up when someone came and down when someone went.
class Chimes {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::chrono::milliseconds length{300};
    // One that no speaker took up within this time is not played.
    static constexpr std::chrono::milliseconds waits{500};

    void play(KannuCallChime chime, Clock::time_point now = Clock::now()) {
        std::lock_guard lock(mutex_);
        if (!playing_ || playing_->chime != chime) wanted_[chime] = now;
    }

    // Whether one is still to be heard, for as long as a speaker asks for sound.
    bool isSounding(Clock::time_point now = Clock::now()) {
        std::lock_guard lock(mutex_);
        return (playing_ && now - askedAt_ < waits) || next(now);
    }

    // The next sound of one channel, at most as loud as amplitude. False where there is none.
    bool read(float* samples, size_t count, int rate, float amplitude,
              Clock::time_point now = Clock::now()) {
        std::lock_guard lock(mutex_);
        askedAt_ = now;
        if (!playing_) {
            const auto chime = next(now);
            if (!chime) return false;
            wanted_[*chime].reset();
            playing_ = Playing{*chime};
        }
        for (size_t i = 0; i < count; ++i, playing_->at += 1.0 / rate)
            samples[i] = amplitude * float(sampleOf(playing_->chime, playing_->at));
        if (playing_->at >= seconds(length)) playing_.reset();
        return true;
    }

private:
    struct Playing {
        KannuCallChime chime;
        double at = 0;
    };

    static constexpr double seconds(std::chrono::milliseconds time) { return time.count() / 1e3; }

    static double sampleOf(KannuCallChime chime, double at) {
        constexpr double first = 0.11;
        constexpr double low = 523.25;
        constexpr double high = 783.99;
        const bool isFirst = at < first;
        const double since = isFirst ? at : at - first;
        const double left = (isFirst ? first : seconds(length)) - at;
        if (left <= 0) return 0;
        const double pitch = (chime == KANNU_CALL_CHIME_CAME) == isFirst ? low : high;
        // Both ends of a note are drawn in, so that neither clicks.
        const double edge = std::fmin(1, std::fmin(since / 0.005, left / 0.02));
        return edge * std::exp(-since / 0.12) * std::sin(2 * 3.14159265358979 * pitch * since);
    }

    std::optional<KannuCallChime> next(Clock::time_point now) const {
        std::optional<KannuCallChime> next;
        for (const auto chime : {KANNU_CALL_CHIME_CAME, KANNU_CALL_CHIME_WENT}) {
            const auto& asked = wanted_[chime];
            if (asked && now - *asked < waits && (!next || *asked < *wanted_[*next])) next = chime;
        }
        return next;
    }

    std::mutex mutex_;
    std::array<std::optional<Clock::time_point>, 2> wanted_;
    std::optional<Playing> playing_;
    Clock::time_point askedAt_;
};

}  // namespace kannu_webrtc
