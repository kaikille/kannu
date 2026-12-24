#pragma once

#include <cstdint>
#include <optional>

#include "kannu/call_engine.h"

namespace kannu {

// Tells speech from how loud each look at a sound finds it. A person counts as speaking for some
// looks after the last loud one, so that the gaps between words do not show. Time is counted in
// looks, so a computer that slept has not been quiet meanwhile. Called under the room's lock.
class SpeechWatch {
public:
    // Decibels below the loudest there is. src/docs/design.md has the measurement.
    static constexpr int quietest = 45;

    explicit SpeechWatch(int holds) : holds_(holds), quiet_(holds) {}

    void look(std::optional<int> loudness) {
        if (loudness && *loudness <= quietest)
            quiet_ = 0;
        else if (quiet_ < holds_)
            ++quiet_;
    }

    bool isSpeaking() const { return quiet_ < holds_; }

private:
    int holds_;
    // The looks since the last loud one.
    int quiet_;
};

// What the looks at a connected link's sound say of the person at its other end.
class SoundWatch {
public:
    SoundWatch(int speechHolds, int mutedAfter) : speech_(speechHolds), mutedAfter_(mutedAfter) {}

    void look(const CallSound& sound) {
        // The loudness stands still while no packet arrives.
        const bool isNew = sound.packets != packets_;
        packets_ = sound.packets;
        speech_.look(isNew ? sound.loudness : std::nullopt);
        if (isNew) {
            quiet_ = 0;
            isAlive_ = isMuted_ = false;
        } else {
            // Of a network that comes back, a sign can arrive a moment before the sound, so one
            // counts only from the next look on.
            isMuted_ = isMuted_ || (quiet_ >= mutedAfter_ && isAlive_);
            isAlive_ = isAlive_ || (quiet_ > 0 && sound.signs > signs_);
            if (quiet_ < mutedAfter_) ++quiet_;
        }
        signs_ = sound.signs;
    }

    bool isSpeaking() const { return speech_.isSpeaking(); }
    bool isMuted() const { return isMuted_; }

private:
    SpeechWatch speech_;
    int mutedAfter_;
    std::uint64_t packets_ = 0;
    std::uint64_t signs_ = 0;
    // The looks in a row that found no sound packet, and whether a sign arrived after the first.
    int quiet_ = 0;
    bool isAlive_ = false;
    bool isMuted_ = false;
};

}  // namespace kannu
