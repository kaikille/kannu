#pragma once

#include <memory>
#include <string>
#include <vector>

#include "kannu/chat_service.h"
#include "kannu/map_people.h"
#include "kannu/models/location_shares_model.h"
#include "kannu/models/map_ground.h"
#include "kannu/models/rows.h"
#include "kannu/models/view_model.h"

namespace kannu::models {

class MapPeopleRows final : public Rows<MapPerson> {
public:
    enum Role {
        AccountId = Qt::UserRole + 1,
        Name,
        IsOwn,
        IsSharing,
        // Invalid for a share that runs until the person stops it.
        Until,
        HasPosition,
        Latitude,
        Longitude,
        // Whole metres.
        Accuracy,
        // Seconds since the position was measured.
        Age,
        IsSilent,
    };

    using Rows::Rows;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

private:
    std::string key(const MapPerson& person) const override { return person.accountId; }
};

// The open map of one chat: who shares their location there and where they are.
class LocationMapModel final : public ViewModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The session makes it")
    // Every member, those who share first and this account first among them.
    Q_PROPERTY(kannu::models::RowList* people READ people CONSTANT)
    Q_PROPERTY(kannu::models::MapGround* ground READ ground CONSTANT)
    // False until the group was read once.
    Q_PROPERTY(bool isLoaded READ isLoaded NOTIFY peopleChanged)
    Q_PROPERTY(int sharingCount READ sharingCount NOTIFY peopleChanged)
    // Whether this account shares, which another device of its own does.
    Q_PROPERTY(bool isOwnSharing READ isOwnSharing NOTIFY peopleChanged)
    Q_PROPERTY(bool isStopping READ isStopping NOTIFY stopChanged)
    // How far the last stop came while the map was open.
    Q_PROPERTY(KannuEnums::StoppedShare stopped READ stopped NOTIFY stopChanged)

public:
    // shares and pictures outlive the model. Without pictures the ground is plain.
    LocationMapModel(Account account, std::string groupId, std::shared_ptr<ChatService> service,
                     LocationSharesModel* shares, MapPictures* pictures,
                     QObject* parent = nullptr);
    ~LocationMapModel() override;

    RowList* people() { return &people_; }
    const MapPeopleRows& peopleRows() const { return people_; }
    MapGround* ground() { return &ground_; }
    bool isLoaded() const { return isLoaded_; }
    int sharingCount() const { return sharingCount_; }
    bool isOwnSharing() const { return isOwnSharing_; }
    bool isStopping() const { return isStopping_; }
    KannuEnums::StoppedShare stopped() const { return stopped_; }

    // Ends this account's share with the group, whichever device runs it.
    Q_INVOKABLE void stop();
    // Asks the relays and the map's server for nothing more. Call as the map closes.
    Q_INVOKABLE void close();

signals:
    void peopleChanged();
    void stopChanged();

private:
    void readMembers();
    void refresh();
    void failOnce(const Error& error);

    const Account account_;
    const std::string groupId_;
    const std::shared_ptr<ChatService> service_;
    const QPointer<LocationSharesModel> shares_;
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
    KannuEnums::StoppedShare stopped_ = KannuEnums::StoppedShare::None;
};

}  // namespace kannu::models
