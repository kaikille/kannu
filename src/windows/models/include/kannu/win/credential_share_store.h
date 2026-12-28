#pragma once

#include <string>
#include <utility>
#include <vector>

#include "kannu/location_share_store.h"

namespace kannu::win {

// The shares this device runs, in Windows' Credential Manager beside the account keys, as one entry
// for each share, since an entry holds 2560 bytes at most. Their names end in the service, as those
// of the account keys do. A PC runs no share of its own and keeps only what is left to tell of a
// Stop, which holds no key.
class CredentialShareStore final : public LocationShareStore {
public:
    // The service is Configuration::keychainService.
    explicit CredentialShareStore(std::string service) : service_(std::move(service)) {}

    std::vector<OwnLocationShare> load(const std::string& accountId) override;
    void save(const std::string& accountId, const std::vector<OwnLocationShare>& shares) override;

private:
    const std::string service_;
};

}  // namespace kannu::win
