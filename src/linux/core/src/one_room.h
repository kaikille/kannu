#pragma once

#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>

namespace kannu {

class RoomTurn;

// The one room a device is in, shared by an account's VoiceRoom and GuestRooms: the last one the
// person asked for. Each wish to be in a room takes a turn, which ends every turn before it, and
// one turn at a time has the microphone. Its lock is taken last: it calls nothing of a room.
class OneRoom : public std::enable_shared_from_this<OneRoom> {
public:
    std::shared_ptr<RoomTurn> ask();

    // Held while a room that gave way to another is being left, which its next leave waits for.
    std::shared_ptr<void> parting() {
        std::lock_guard lock(mutex_);
        ++partings_;
        return std::shared_ptr<void>(nullptr, [rooms = shared_from_this()](void*) {
            std::lock_guard lock(rooms->mutex_);
            --rooms->partings_;
            rooms->changed_.notify_all();
        });
    }

    void waitForPartings() {
        std::unique_lock lock(mutex_);
        changed_.wait(lock, [this] { return partings_ == 0; });
    }

private:
    friend class RoomTurn;

    std::mutex mutex_;
    std::condition_variable changed_;
    std::uint64_t asked_ = 0;
    // The turn that stands and the one that has the microphone, 0 for none.
    std::uint64_t standing_ = 0;
    std::uint64_t speaking_ = 0;
    int partings_ = 0;
};

class RoomTurn {
public:
    RoomTurn(std::shared_ptr<OneRoom> rooms, std::uint64_t number)
        : rooms_(std::move(rooms)), number_(number) {}
    ~RoomTurn() { giveBackMicrophone(); }

    RoomTurn(const RoomTurn&) = delete;
    RoomTurn& operator=(const RoomTurn&) = delete;

    // Whether the person has asked for no other room since, nor left this one. A room checks it
    // under its own lock before it shows that the device is in.
    bool stands() const {
        std::lock_guard lock(rooms_->mutex_);
        return rooms_->standing_ == number_;
    }

    bool isBefore(const RoomTurn& other) const { return number_ < other.number_; }

    void withdraw() {
        std::lock_guard lock(rooms_->mutex_);
        if (rooms_->standing_ != number_) return;
        rooms_->standing_ = 0;
        rooms_->changed_.notify_all();
    }

    // Waits until the turn before has given the microphone back. False once this one stands no
    // more, and then the engine must not start.
    bool takeMicrophone() {
        std::unique_lock lock(rooms_->mutex_);
        rooms_->changed_.wait(lock, [this] {
            return rooms_->standing_ != number_ || rooms_->speaking_ == 0;
        });
        if (rooms_->standing_ != number_) return false;
        rooms_->speaking_ = number_;
        return true;
    }

    // Once the engine has stopped, or did not start.
    void giveBackMicrophone() {
        std::lock_guard lock(rooms_->mutex_);
        if (rooms_->speaking_ != number_) return;
        rooms_->speaking_ = 0;
        rooms_->changed_.notify_all();
    }

private:
    const std::shared_ptr<OneRoom> rooms_;
    const std::uint64_t number_;
};

inline std::shared_ptr<RoomTurn> OneRoom::ask() {
    std::lock_guard lock(mutex_);
    standing_ = ++asked_;
    changed_.notify_all();
    return std::make_shared<RoomTurn>(shared_from_this(), standing_);
}

}  // namespace kannu
