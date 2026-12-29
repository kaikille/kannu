#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "kannu/chat_service.h"
#include "kannu/map_people.h"
#include "kannu/win/location_shares_model.h"
#include "kannu/win/map_ground.h"
#include "kannu/win/rows.h"
#include "kannu/win/view_model.h"

namespace kannu::win {

using MapPeopleRows = Rows<MapPerson, &MapPerson::accountId>;

// The open map of one chat: who shares their location there and where they are.
class LocationMapModel final : public ViewModel {
public:
    // Without pictures the ground is plain.
    LocationMapModel(Dispatcher& dispatcher, Account account, std::string groupId,
                     std::shared_ptr<ChatService> service,
                     std::shared_ptr<LocationSharesModel> shares,
                     std::shared_ptr<MapPictures> pictures);
    ~LocationMapModel() override;

    const std::string& groupId() const { return groupId_; }
    // Every member, those who share first and this account first among them.
    const MapPeopleRows& people() const { return people_; }
    MapPeopleRows& people() { return people_; }
    MapGround& ground() { return ground_; }
    // False until the group was read once.
    bool isLoaded() const { return isLoaded_; }
    int sharingCount() const { return sharingCount_; }
    // Whether this account shares, which another device of its own does.
    bool isOwnSharing() const { return isOwnSharing_; }
    bool isStopping() const { return isStopping_; }
    // How far the last stop came while the map was open.
    const std::optional<LocationShares::Stopped>& stopped() const { return stopped_; }

    // Ends this account's share with the group, whichever device runs it.
    void stop();
    // Asks the relays and the map's server for nothing more. Call as the map closes.
    void close();

private:
    void readMembers();
    void refresh();
    void failOnce(const Error& error);

    const Account account_;
    const std::string groupId_;
    const std::shared_ptr<ChatService> service_;
    // The session's, which may go first.
    const std::weak_ptr<LocationSharesModel> shares_;
    Signal<const std::string&>::Connection groupChanged_ = 0;
    Signal<const Error&>::Connection mapFailed_ = 0;
    MapPeopleRows people_;
    MapGround ground_;
    std::vector<GroupMember> members_;
    // Whether the members are being read, and whether they changed since that began.
    bool isReading_ = false;
    bool isReadDue_ = false;
    bool isLoaded_ = false;
    bool isClosed_ = false;
    bool hasFailed_ = false;
    int sharingCount_ = 0;
    bool isOwnSharing_ = false;
    bool isStopping_ = false;
    std::optional<LocationShares::Stopped> stopped_;
};

}  // namespace kannu::win
