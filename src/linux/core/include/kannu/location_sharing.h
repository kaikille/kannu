#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include "kannu/location_shares.h"

namespace kannu {

// An account's LocationShares, made by the first call that needs it, since reading the store waits
// for the system's store of secrets. One that could not be made is tried again by the next call.
class LocationSharing {
public:
    using Make = std::function<std::unique_ptr<LocationShares>()>;

    // onChange is LocationShares::changes'.
    LocationSharing(Make make, std::function<void(const std::string& groupId)> onChange)
        : make_(std::move(make)), onChange_(std::move(onChange)) {}

    // Blocks while it is made, and throws what that throws.
    LocationShares& shares() {
        std::lock_guard lock(mutex_);
        if (!shares_) {
            auto made = make_();
            changes_ = made->changes(onChange_);
            shares_ = std::move(made);
            made_ = shares_.get();
        }
        return *shares_;
    }
    // Null until it is made. Does not block.
    LocationShares* made() const { return made_; }

private:
    const Make make_;
    const std::function<void(const std::string&)> onChange_;
    std::mutex mutex_;
    std::unique_ptr<LocationShares> shares_;
    std::atomic<LocationShares*> made_ = nullptr;
    // Ends before them, being below them.
    std::unique_ptr<Subscription> changes_;
};

}  // namespace kannu
