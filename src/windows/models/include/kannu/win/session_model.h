#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>

#include "kannu/call_log.h"
#include "kannu/chat_service.h"
#include "kannu/guest_rooms.h"
#include "kannu/win/audio_devices_model.h"
#include "kannu/win/call_choices_model.h"
#include "kannu/win/chat_models.h"
#include "kannu/win/group_models.h"
#include "kannu/win/guest_rooms_model.h"
#include "kannu/win/location_map_model.h"
#include "kannu/win/location_shares_model.h"
#include "kannu/win/map_pictures.h"
#include "kannu/win/room_calls.h"
#include "kannu/win/sign_in_model.h"
#include "kannu/win/sign_out_models.h"
#include "kannu/win/view_model.h"
#include "kannu/win/voice_room_model.h"

namespace kannu::win {

enum class Phase { loading, unavailable, welcome, signingIn, ready, signingOut };

// Whose secret key the clipboard holds, if one that Kannu copied: that of the account that is
// signed in or was signed out of last, or of one before it.
enum class CopiedKey { none, thisAccount, earlierAccount };

// The times SessionModel waits, apart so that a test can shorten them.
struct SessionTiming {
    // How often what is still being published for the account is read.
    std::chrono::milliseconds setupPoll{1000};
    // How often the storage is tried again while another Kannu holds it, and for how long: longer
    // than one that closes takes, in app/window.cpp.
    std::chrono::milliseconds storageRetry{500};
    std::chrono::milliseconds storageWait{30000};
    // How long a sign-out runs before the person may close Kannu in the middle of it, as on Linux.
    std::chrono::milliseconds signOutPatience{60000};
    // How often the app looks whether a relay is connected.
    std::chrono::milliseconds connectionLook{ConnectionWatch::interval};
};

// The app's way in: opens Marmot, picks the screen to show, and makes each screen's model.
class SessionModel final : public ViewModel {
public:
    using ServiceFactory = std::function<std::shared_ptr<ChatService>()>;
    using EngineFactory = std::function<std::shared_ptr<CallEngine>()>;
    using GuestRoomsFactory = std::function<std::shared_ptr<GuestRooms>(
        const Account&, std::shared_ptr<ChatService>, std::shared_ptr<VoiceRoom>)>;
    using SharesFactory = std::function<std::unique_ptr<LocationShares>(
        const Account&, std::shared_ptr<ChatService>)>;

    SessionModel(Dispatcher& dispatcher, ServiceFactory makeService,
                 SessionTiming timing = {}, EngineFactory makeEngine = {},
                 GuestRoomsFactory makeGuestRooms = {},
                 std::shared_ptr<AudioDevicesModel> audioDevices = {},
                 std::shared_ptr<CallChoicesModel> callChoices = {},
                 std::shared_ptr<CallLog> callLog = {});
    ~SessionModel() override;

    // Gives the chats a map. Call before load.
    void setMap(SharesFactory makeShares, std::shared_ptr<MapPictures> pictures);

    Phase phase() const { return phase_; }
    // Whether another Kannu holds the storage, in the loading phase. changed comes with each try.
    bool isWaitingForStorage() const { return isWaitingForStorage_; }
    // Why Marmot could not be opened, in the unavailable phase.
    const std::optional<Error::Code>& unavailableError() const { return unavailableError_; }
    const std::string& unavailableDetail() const { return unavailableDetail_; }
    // The sign-in under way, in the signingIn phase.
    const std::shared_ptr<SignInModel>& signIn() const { return signIn_; }
    const std::optional<Account>& account() const { return account_; }
    // What is still being published for the account, empty once the network has all of it.
    const std::optional<AccountSetupState>& pendingSetup() const { return pendingSetup_; }
    bool isWorking() const { return isWorking_; }
    // True when an earlier sign-out stopped before the account was gone, until signOutWasRead.
    bool isSignOutUnfinished() const { return isSignOutUnfinished_; }
    // What signing out could not do, until signOutWasRead. Empty when it did everything.
    const std::optional<SignOutResult>& signOutNotice() const { return signOutNotice_; }
    CopiedKey copiedKey() const;
    // Whether the last sign-out left that copy as the only one Kannu has, until signOutWasRead.
    bool isKeyOnlyCopied() const { return signedOutId_ && copiedSecret_->accountId(); }
    // Whether a sign-out runs so long that it may hang.
    bool isSignOutSlow() const { return isSignOutSlow_; }
    // Whether the app closes by itself once the sign-out under way is over. It does so when
    // isReadyToClose, and stays where the account, or data of it, is still on this device, and
    // where isKeyOnlyCopied.
    bool isClosing() const { return isClosing_; }
    // Where the account made room for another key, it closes once the sign-in with that one has
    // begun, which goes on at the next start, and stays where it failed.
    bool isReadyToClose() const {
        return isClosing_ && (phase_ == Phase::welcome || phase_ == Phase::signingIn);
    }

    // Opens the storage, also again from the unavailable phase.
    void load();
    void createAccount();
    void signInWithKey(const std::string& secretKey);
    // Leaves the rooms and the account's chats, removes it from this device and opens the storage
    // again, which erases what is left there, then goes on with a new key. It can take minutes.
    void signOut();
    // Signs out, then goes on to the sign-in with the key that a signOutQuestion accepted.
    void useOtherKey(std::shared_ptr<const std::string> key);
    void signOutWasRead();
    // Call when the clipboard no longer holds the secret key that Kannu copied.
    void copiedKeyIsGone() { copiedSecret_->setAccountId({}); }
    // Call when the window is closed. True while signing out runs: the window then has to stay
    // until isReadyToClose, and no new key is made.
    bool closeOnceSignedOut();
    // Call when the app comes back to the front: the network may have come back meanwhile.
    void becameActive();

    // Each screen's model, empty outside the ready phase. The view owns it; it stops following
    // Marmot when the view lets it go.
    std::shared_ptr<ChatListModel> chatList();
    std::shared_ptr<ConversationModel> conversation(const std::string& groupId);
    // Empty without setMap too. The map is open from here on, and the one before it is not.
    std::shared_ptr<LocationMapModel> map(const std::string& groupId);
    std::shared_ptr<NewGroupModel> newGroup();
    std::shared_ptr<InviteModel> invite(const std::string& groupId);
    std::shared_ptr<SignOutModel> signOutQuestion();
    std::shared_ptr<SecretKeyModel> secretKey();
    // For as long as an account is signed in, and empty otherwise.
    const std::shared_ptr<ConnectionModel>& connection() const { return connection_; }
    // The account's voice rooms, for as long as it is signed in. Empty without an engine.
    const std::shared_ptr<VoiceRoomModel>& voiceRoom() const { return voiceRoom_; }
    // The account's guest rooms, as long. Empty without their factory or without an engine.
    const std::shared_ptr<GuestRoomsModel>& guestRooms() const { return guestRooms_; }
    // Who shares their location with the account's groups, as long. Empty without setMap.
    const std::shared_ptr<LocationSharesModel>& locations() const { return locations_; }
    // The microphone and the speaker of every room. Empty where they cannot be picked.
    const std::shared_ptr<AudioDevicesModel>& audioDevices() const { return audioDevices_; }
    // The volumes, push to talk and the chimes of every room, empty in a test without them.
    const std::shared_ptr<CallChoicesModel>& callChoices() const { return callChoices_; }
    // Leaves the voice or guest room this device is in, or is on its way into, and calls left once
    // the leave is sent or has failed. It waits for the calls before it, a leave among them, and
    // for a sign-out to its end. False when there is nothing to wait for. left runs off the app's
    // thread, which may be waiting.
    bool leaveRoom(std::function<void()> left);
    // Call when the window is closed and no sign-out is under way. Leaves the room as above, closes
    // the map, stores the drafts and waits for the messages and the ends of shares on their way,
    // then calls done on the app's thread.
    // False when there is nothing to wait for.
    bool finish(std::function<void()> done);

private:
    struct FirstAccount {
        std::optional<Account> account;
        std::optional<SignInProgress> pending;
    };
    struct Loaded {
        std::shared_ptr<ChatService> service;
        FirstAccount first;
        std::optional<SignOutResult> unreadSignOut;
    };
    struct SignedOut {
        SignOutResult result;
        // The storage opened again, or why it was not.
        std::variant<Loaded, Error> opened;
    };
    struct Rooms {
        std::shared_ptr<GuestRooms> guests;
        std::shared_ptr<VoiceRoom> voice;

        std::function<void()> leaving() const;
    };
    static FirstAccount firstAccount(ChatService& service);
    static Loaded openStorage(const ServiceFactory& makeService);
    static std::variant<Loaded, Error> tryOpenStorage(const ServiceFactory& makeService);

    void open(std::chrono::steady_clock::time_point deadline);
    void openingFailed(const Error& error, std::chrono::steady_clock::time_point deadline);
    void install(Loaded loaded);
    void reopen();
    void endSignIn();
    void signOutFor(std::shared_ptr<const std::string> otherKey);
    // Signs in with the other key, or with a new one, once the person has read what a sign-out has
    // to tell.
    void signInUnasked();
    void leaveAccount(SignedOut signedOut);
    void forgetSignOut();
    Rooms rooms() const;
    void show(const FirstAccount& first);
    void showSignIn(const SignInProgress& progress);
    void enter(const Account& account);
    void followCall();
    void makeLocations();
    void closeMap();
    // The picked devices, the choices and the log, each of which names people.
    void forgetCalls();
    void watchSetup();
    void setPhase(Phase phase);
    void setWorking(bool working);
    template <typename Work, typename Done>
    void work(Work body, Done done, std::function<void()> failed = {});

    ServiceFactory makeService_;
    const SessionTiming timing_;
    EngineFactory makeEngine_;
    GuestRoomsFactory makeGuestRooms_;
    const std::shared_ptr<AudioDevicesModel> audioDevices_;
    const std::shared_ptr<CallChoicesModel> callChoices_;
    const std::shared_ptr<CallLog> callLog_;
    std::shared_ptr<ChatService> service_;
    bool isLoading_ = false;
    bool isStarting_ = true;
    // Whether a storage with no account gets a new key by itself: the one the app starts with, and
    // the one after a sign-out.
    bool makesKey_ = true;
    bool isWaitingForStorage_ = false;
    Phase phase_ = Phase::loading;
    std::optional<Error::Code> unavailableError_;
    std::string unavailableDetail_;
    std::shared_ptr<SignInModel> signIn_;
    std::optional<Account> account_;
    std::optional<AccountSetupState> pendingSetup_;
    const std::shared_ptr<RoomCalls> roomCalls_ = std::make_shared<RoomCalls>();
    std::shared_ptr<VoiceRoomModel> voiceRoom_;
    std::shared_ptr<GuestRoomsModel> guestRooms_;
    SharesFactory makeShares_;
    std::shared_ptr<MapPictures> pictures_;
    std::shared_ptr<LocationSharesModel> locations_;
    // The view's, the last one it asked for.
    std::weak_ptr<LocationMapModel> map_;
    std::shared_ptr<ConnectionModel> connection_;
    // Counts the setup watches started, so a watch that a newer one replaced does nothing.
    int setupWatch_ = 0;
    bool isWorking_ = false;
    bool isSignOutUnfinished_ = false;
    std::optional<SignOutResult> signOutNotice_;
    // The account that was signed out of, until that was read.
    std::optional<std::string> signedOutId_;
    const std::shared_ptr<CopiedSecret> copiedSecret_ = std::make_shared<CopiedSecret>();
    const Signal<>::Connection copiedChanged_;
    // What to sign in with once the account is gone. It waits for what the sign-out has to tell.
    std::shared_ptr<const std::string> otherKey_;
    // The notice that was read while the storage was closed.
    std::optional<SignOutResult> readSignOut_;
    // Counts the sign-outs started, so that one's wait says nothing of the next.
    int signOuts_ = 0;
    bool isSignOutSlow_ = false;
    bool isClosing_ = false;
};

}  // namespace kannu::win
