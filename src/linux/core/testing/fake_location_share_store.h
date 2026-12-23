#pragma once

#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "kannu/location_share_store.h"
#include "kannu/models.h"

namespace kannu::test {

// A store in memory. Given to a second LocationShares it stands for a restart, and with one of its
// saved() lists for a phone stopped right after that save.
class FakeLocationShareStore final : public LocationShareStore {
public:
    using Shares = std::vector<OwnLocationShare>;

    FakeLocationShareStore() = default;
    FakeLocationShareStore(const std::string& accountId, Shares shares) {
        shares_[accountId] = std::move(shares);
    }

    void setFailure(std::optional<Error> failure) {
        std::lock_guard lock(mutex_);
        failure_ = std::move(failure);
    }
    // Fails every save of a share, as a full disk does. An empty list can still be saved.
    void setIsFull(bool isFull) {
        std::lock_guard lock(mutex_);
        isFull_ = isFull;
    }
    // Runs before and after each save, on the saving thread. Neither may call the LocationShares.
    void beforeSave(std::function<void()> before) {
        std::lock_guard lock(mutex_);
        before_ = std::move(before);
    }
    void onSave(std::function<void()> after) {
        std::lock_guard lock(mutex_);
        after_ = std::move(after);
    }
    // Every list that was saved, in order.
    std::vector<Shares> saved() {
        std::lock_guard lock(mutex_);
        return saved_;
    }

    Shares load(const std::string& accountId) override {
        std::lock_guard lock(mutex_);
        if (failure_) throw *failure_;
        return shares_[accountId];
    }

    void save(const std::string& accountId, const Shares& shares) override {
        std::function<void()> before;
        std::function<void()> after;
        {
            std::lock_guard lock(mutex_);
            before = before_;
        }
        if (before) before();
        {
            std::lock_guard lock(mutex_);
            if (failure_) throw *failure_;
            if (isFull_ && !shares.empty()) throw Error(Error::Code::other, "the disk is full");
            shares_[accountId] = shares;
            saved_.push_back(shares);
            after = after_;
        }
        if (after) after();
    }

private:
    std::mutex mutex_;
    std::optional<Error> failure_;
    bool isFull_ = false;
    std::function<void()> before_;
    std::function<void()> after_;
    std::map<std::string, Shares> shares_;
    std::vector<Shares> saved_;
};

}  // namespace kannu::test
