#pragma once

#include <string>
#include <utility>
#include <vector>

#include "kannu/location_share_store.h"

namespace kannu::models {

// The shares this device runs, in the desktop's keyring beside the account keys, as one item for
// each account. Every call waits for the keyring, which may ask the person to unlock it.
class KeyringShareStore final : public LocationShareStore {
public:
    // The service is Configuration::keychainService.
    explicit KeyringShareStore(std::string service) : service_(std::move(service)) {}

    std::vector<OwnLocationShare> load(const std::string& accountId) override;
    void save(const std::string& accountId, const std::vector<OwnLocationShare>& shares) override;

private:
    const std::string service_;
};

}  // namespace kannu::models
