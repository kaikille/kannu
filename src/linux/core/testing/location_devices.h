#pragma once

#include <atomic>
#include <ctime>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "fake_chat_service.h"
#include "fake_location_share_store.h"
#include "fake_position_transport.h"
#include "kannu/location_shares.h"

namespace kannu::test {

// The devices of a few people who share groups and a relay for their positions, in memory.
class LocationDevices {
public:
    struct Device {
        std::shared_ptr<FakeChatService> service = std::make_shared<FakeChatService>();
        std::shared_ptr<FakeLocationShareStore> store = std::make_shared<FakeLocationShareStore>();
    };

    LocationDevices(std::vector<std::string> groups, std::vector<std::string> members)
        : groups_(std::move(groups)), members_(std::move(members)) {}

    Device add(const std::string& account) { return add(account, Device()); }
    Device add(const std::string& account, const Device& device) {
        for (const auto& id : groups_) device.service->setMembers(members_, id);
        device.service->setHub(hub);
        hub->add(device.service, account);
        return device;
    }
    std::unique_ptr<LocationShares> make(const std::string& account, const Device& device) {
        ++made;
        return std::make_unique<LocationShares>(
            testAccount(account), device.service,
            std::make_shared<FakePositionTransport>(
                std::vector<std::shared_ptr<FakePositionRelay>>{relay}),
            device.store);
    }
    // A phone of that account.
    std::unique_ptr<LocationShares> phone(const std::string& account) {
        return make(account, add(account));
    }
    // Made up, and measured now.
    static Position at(double latitude, double longitude) {
        return {latitude, longitude, 12, std::time(nullptr)};
    }

    // How many LocationShares there were.
    std::atomic<int> made = 0;
    const std::shared_ptr<FakeGroupHub> hub = std::make_shared<FakeGroupHub>();
    const std::shared_ptr<FakePositionRelay> relay = std::make_shared<FakePositionRelay>();

private:
    const std::vector<std::string> groups_;
    const std::vector<std::string> members_;
};

}  // namespace kannu::test
