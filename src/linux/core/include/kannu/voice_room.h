#pragma once

#include <array>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "kannu/call_choices.h"
#include "kannu/call_engine.h"
#include "kannu/call_signal.h"
#include "kannu/chat_service.h"
#include "kannu/room_connection.h"

namespace kannu {

template <typename Value>
class Listeners;
class OneRoom;
class PauseWatch;
class RoomTurn;
template <typename Peer>
class Chimes;
class SoundWatch;
class SpeechWatch;
class Tasks;

struct VoiceRoomTiming {
    // A join, an offer or an answer older or newer than this by its sender's clock is not
    // acted on.
    std::chrono::seconds maxEventAge{60};
    // A link that has not connected within this time has failed.
    std::chrono::milliseconds connectTimeout{30000};
    // How often a device in a room looks whether the app was paused, and whether a link that
    // failed calls for a join.
    std::chrono::milliseconds pauseCheck{5000};
    // A device says its join again this long after a link that was connected failed, and then this
    // long after each such join while the link is still failed.
    std::array<std::chrono::milliseconds, 4> joinAgainAfter{
        std::chrono::milliseconds{1000}, std::chrono::milliseconds{10000},
        std::chrono::milliseconds{30000}, std::chrono::milliseconds{90000}};
    // A link that was connected for this long has all those joins again when it fails.
    std::chrono::milliseconds linkHolds{60000};
    // How often a device in a room looks who is speaking and who is muted.
    std::chrono::milliseconds soundCheck{200};
    // How long a person counts as speaking after the last loud look.
    std::chrono::milliseconds speechHolds{800};
    // A link that lives and brought no sound packet for this long is a muted person's.
    std::chrono::milliseconds mutedAfter{1000};
    // Several who come, or go, within this time are one chime.
    std::chrono::milliseconds chimesApart{1000};
    // A device in a room says so when it has sent the room nothing for this long.
    std::chrono::milliseconds hereEvery{300000};
    // It says so this long after a switch of its hearing, once for all the switches meanwhile.
    std::chrono::milliseconds hereGathers{1000};
    // A watched screen whose pictures stop is watched for this long still, and longer while its
    // device connects again.
    std::chrono::milliseconds watchHolds{10000};
    // Outside the room a device stays on record this long after its newest event.
    std::chrono::seconds recordHolds{720};
    // How often the record is looked through for those whose time is up.
    std::chrono::milliseconds recordCheck{30000};
};

// The voice rooms of one account on this device: the room it is in, its links to the other
// devices there, and who was seen in the rooms it is not in. src/docs/design.md has the rules as
// the spec every platform follows; VoiceRoomModel.swift implements them on the Mac.
class VoiceRoom {
public:
    struct Participant {
        CallPeer id;
        // Empty when the group's member list has no name for the account.
        std::optional<std::string> name;
        bool isOwnAccount = false;
        // Empty for a device seen in a room this device is not in.
        std::optional<CallLinkState> link;
        // Whether pictures of the device's screen arrive.
        bool isSharingScreen = false;
        // Whether its screen is the one this device watches.
        bool isWatched = false;
        // Whether the link was connected before in this stay, is not now, and may come back by
        // itself: it is being opened anew, or it failed and this device still says its join for it.
        bool isConnectingAgain = false;
        // Whether the person speaks. It changes all through a call, so a view updates the row it
        // has in place of making it anew.
        bool isSpeaking = false;
        // Whether the device sends no sound, as every app does while muted. A guest's page sends
        // silence and is not told from a quiet person.
        bool isMuted = false;
        // Whether the device said that its person hears nobody.
        bool isDeafened = false;
        // How loud this device plays them, in percent, by CallChoices.
        int volume = CallChoices::normalVolume;

        bool operator==(const Participant&) const = default;
    };

    struct State {
        std::optional<std::string> joinedGroupId;
        bool isJoining = false;
        // Whether this room or a guest room is being made or joined, while which both their Join
        // buttons are off.
        bool isOpeningRoom = false;
        // What the person chose for every room, in a room or not, see CallChoices.
        bool isMuted = false;
        bool isDeafened = false;
        // Whether this device shows its screen to the room.
        bool isSharingScreen = false;
        // The other devices in the joined room.
        std::vector<Participant> participants;
        // The device whose screen the person watches, by watchScreen. No screen opens by itself.
        std::optional<CallPeer> watchedScreen;
        // Whether pictures of it arrive. They stop for a moment while its device connects again.
        bool isWatchedScreenOn = false;
        // What this device sends of its screen, kept from one room to the next.
        ShareSettings shareSettings;
        // How the call is, over all participants.
        RoomConnection connection = RoomConnection::alone;
        // By group, the devices seen in a room this device is not in. Only a hint: one that
        // dropped out without leaving stays listed for recordHolds.
        std::map<std::string, std::vector<Participant>> seen;
        // Whether the person at this device speaks, as the others hear it.
        bool isSpeaking = false;
        // Whether they are heard, by isMuted, isDeafened and the push-to-talk key.
        Talking talking = Talking::open;

        bool operator==(const State&) const = default;
    };

    using Timing = VoiceRoomTiming;

    using Clock = std::function<Timestamp()>;
    using MakeId = std::function<std::string()>;
    // Goes on while the computer sleeps, whatever its clock is set to.
    using Uptime = std::function<std::chrono::milliseconds()>;

    // Follows the groups' events and the engine from here on. An empty clock reads the system's,
    // an empty makeId gives CallSignal::randomId and an empty uptime the computer's.
    VoiceRoom(Account account, std::shared_ptr<ChatService> service,
              std::shared_ptr<CallEngine> engine, Timing timing = Timing(), Clock now = {},
              MakeId makeId = {}, Uptime uptime = {});
    // Leaves the room it is in, which waits for the leave to be sent.
    ~VoiceRoom();

    VoiceRoom(const VoiceRoom&) = delete;
    VoiceRoom& operator=(const VoiceRoom&) = delete;

    // What it sent, received and dropped, for finding out why a link did not come up. The lines
    // name an account by the first 8 digits of its key and the moments it joined.
    void setLog(std::function<void(const std::string&)> log);
    // Runs at the start of every join with its turn, without the room's lock. A device is in one
    // room at a time, so the guest rooms give way here. Setting another waits for a call that
    // runs.
    void setBeforeJoining(std::function<void(const RoomTurn&)> beforeJoining);
    // What the person chose for their calls, followed from here on. Set before the first join, and
    // shared with the guest rooms. A room without has choices of its own.
    void setChoices(std::shared_ptr<CallChoices> choices);
    // The choices it follows, which its mute and deafen buttons change.
    std::shared_ptr<CallChoices> choices();
    // What the guest rooms share with this room, so that the device is in one of them.
    const std::shared_ptr<OneRoom>& oneRoom() const { return oneRoom_; }
    // Leaves what was joined, or was being joined, before that turn. Does not wait for it.
    void giveWay(const RoomTurn& turn);
    // For State::isOpeningRoom, from the guest rooms.
    void setIsOpeningGuestRoom(bool isOpening);

    State state();
    // For the bar that shows how loud the microphone is, read as often as it is drawn.
    MicrophoneLevel microphone();
    // Every change of the state. The handler runs under the room's lock: it must not call the
    // room.
    std::unique_ptr<Subscription> changes(std::function<void(const State&)> onChange);

    // Each blocks until the engine and the service have answered. join throws Error and leaves
    // the room it is in first. The last room the person asked for is the one the device ends up
    // in: a join returns without the room once another was asked for, or this one was left.
    void join(const std::string& groupId) { joining(groupId)(); }
    void leave() { leaving()(); }

    // The same in two parts, for a caller that may not block and whose calls must count in their
    // order: the choice is taken at once, and what is returned, which must be run, blocks.
    [[nodiscard]] std::function<void()> joining(const std::string& groupId);
    [[nodiscard]] std::function<void()> leaving();

    bool canShareScreen();
    // Blocks while the person picks what to share. Throws Error, screenNotPicked among them.
    void startScreenShare();
    void stopScreenShare();
    // For the share that runs and for later ones. Does not wait for the engine.
    void setShareSettings(const ShareSettings& settings);
    // Watches this device's screen, in place of another's, until its share ends or stopWatching.
    // Nothing for a device that shares none.
    void watchScreen(const CallPeer& peer);
    void stopWatching();
    // The pictures of a device's screen, for a view to draw; nothing for a device with no link.
    // Never called under a lock that a handler takes.
    std::unique_ptr<Subscription> screenFrames(const CallPeer& peer,
                                               std::function<void(const ScreenFrame&)> onFrame);

private:
    struct Link {
        enum class Phase { offering, answering, established };

        // What the two devices call the link in their events. The offering device picked it.
        std::string id;
        // What the engine calls it. Never taken from an event, so no member can aim at another
        // member's link.
        std::string engineId;
        Phase phase = Phase::offering;
        // Whether this device offered it. Set as the link is made, and the phase then moves on.
        bool isOwn = phase == Phase::offering;
        CallLinkState state = CallLinkState::connecting;
        bool hasConnected = false;
        bool screenIsOn = false;
        // Null while it is not connected.
        std::shared_ptr<SoundWatch> sound = nullptr;
        // The volume the engine was last asked for.
        int volume = CallChoices::normalVolume;

        // Whether it carries sound or is being opened. One that lost its packets does not count.
        bool isAlive() const {
            return state == CallLinkState::connected ||
                   (state == CallLinkState::connecting && !hasConnected);
        }
    };

    // A device whose link was connected in this stay. Times are the uptime's.
    struct Reached {
        std::chrono::milliseconds connectedAt{0};
        // The joins said for its failed link since a link to it last held.
        std::size_t joins = 0;
        // When the next one is due, or after the last when it is given up; empty once it is.
        std::optional<std::chrono::milliseconds> due;
    };

    using Members = std::map<std::string, GroupMember>;

    // What is left of a departure once the room's state is cleared: the engine and the leave,
    // both done without the lock.
    struct Departure {
        std::string groupId;
        std::string session;
        std::shared_ptr<RoomTurn> turn;
    };

    // Called without the lock.
    void enter(const std::string& groupId, const std::shared_ptr<RoomTurn>& turn);
    void finish(const Departure& departure);
    void stopEngine(RoomTurn& turn);
    void handle(const GroupEvent& event);
    Members memberList(const std::string& groupId);
    bool isMember(const std::string& accountId, const std::string& groupId);
    void send(const CallSignal& signal, const std::string& session, const std::string& groupId);
    void apply(const CallLinkUpdate& update);
    void apply(const CallScreenUpdate& update);
    // Goes on watching without pictures for timing_.watchHolds.
    void holdWatch();
    void endWatch();
    // Says the join again after a pause, unless every link lives, and for a link that failed.
    void joinAgain(const std::string& session);
    bool hasRelay();
    // One look at each connected link's sound and at the own.
    void lookAtSounds(const std::string& session);
    // Takes over the newest choices.
    void follow();
    // Each tells the engine what the newest choice has: how loud to play the link to peer, whether
    // to play it at all, and whether the microphone is closed.
    void syncVolume(const CallPeer& peer);
    void syncPlaying(const CallPeer& peer);
    void syncMicrophone();
    void sendHere(const std::string& session, bool isDeafened, std::uint64_t number);

    // Called with the lock held.
    void receive(const CallSignal& signal, const CallPeer& peer, const std::string& groupId,
                 Timestamp sentAt);
    void startOffer(const CallPeer& peer);
    void receiveOffer(const std::string& sdp, const std::string& linkId, const CallPeer& peer,
                      const CallPeer& me);
    void receiveAnswer(const std::string& sdp, const std::string& linkId, const CallPeer& peer);
    void open(const Link& link, const CallPeer& peer);
    void negotiate(const Link& link, const CallPeer& peer, std::function<CallSignal()> describe);
    void fail(const std::string& engineId);
    void closeLink(const CallPeer& peer);
    // Closes the link to a device that is in the room no more.
    void part(const CallPeer& peer);
    void play(std::optional<CallChime> chime);
    // Looks every pauseCheck whether to say the join again.
    void watchLinks(const std::string& session);
    // Looks every soundCheck who is speaking and who is muted.
    void watchSounds(const std::string& session);
    // Has the device tell the room of its hearing a moment from now.
    void oweHere();
    // Says that the device is in the room, and whether it is deafened, or once the one on its way
    // has gone.
    void sayHere();
    // Says so when one is owed, or when the device has long said nothing.
    void sayHereWhenDue();
    // Puts a device on record in a room this device is not in.
    void record(const CallPeer& peer, const std::string& groupId, Timestamp sentAt);
    // Takes those off the record whose time is up.
    void trimRecord();
    // Looks through the record every recordCheck for as long as it holds someone.
    void watchRecord();
    // How many looks fit in that time.
    int looksIn(std::chrono::milliseconds time) const;
    // The devices whose link was connected and failed.
    std::vector<Reached*> lost();
    // Whether a join is due for one of them.
    bool isJoinDue();
    void countJoin();
    // Empty when the device is in no room.
    std::optional<Departure> depart();
    void endRoom();
    // The turn of the room it is in when this account is no longer a member there, else null.
    std::shared_ptr<RoomTurn> dropNonMembers(const std::string& groupId);
    void publish();
    Participant participant(const CallPeer& peer, const std::optional<std::string>& groupId,
                            std::optional<CallLinkState> link) const;
    void note(const std::string& line);

    const Account account_;
    const std::shared_ptr<ChatService> service_;
    const std::shared_ptr<CallEngine> engine_;
    const Timing timing_;
    const Clock now_;
    const MakeId makeId_;
    const std::shared_ptr<Listeners<State>> listeners_;
    const std::shared_ptr<OneRoom> oneRoom_;

    std::mutex logMutex_;
    std::function<void(const std::string&)> log_;
    std::mutex beforeJoiningMutex_;
    std::function<void(const RoomTurn&)> beforeJoining_;

    // Held while the engine takes the share settings, so it ends with the newest. Taken before
    // mutex_, never after it.
    std::mutex shareSettingsMutex_;
    // The same for whether this device's microphone is closed, for the volumes and for whether the
    // links are played.
    std::mutex mutingMutex_;
    std::mutex volumeMutex_;
    std::mutex playingMutex_;
    std::mutex mutex_;
    State state_;
    // The newest join and its group, and the turn of the room the device is in.
    std::shared_ptr<RoomTurn> asked_;
    std::string askedGroupId_;
    bool isOpeningGuestRoom_ = false;
    std::shared_ptr<RoomTurn> turn_;
    std::optional<std::string> session_;
    std::set<std::string> ownSessions_;
    std::map<CallPeer, Link> links_;
    std::map<CallPeer, Reached> reached_;
    // The choice that the engine was last asked to follow. The state may be ahead of it.
    // The choices as follow() last found them.
    CallChoices::State followed_;
    bool isJoiningAgain_ = false;
    std::unique_ptr<SpeechWatch> ownSpeech_;
    std::shared_ptr<CallChoices> choices_;
    const std::unique_ptr<Chimes<CallPeer>> chimes_;
    std::optional<CallPeer> watchedScreen_;
    // While its pictures are out and may still come back. The number tells an older wait from the
    // newest.
    bool isWatchHeld_ = false;
    std::uint64_t watchHold_ = 0;
    // What each device in the room said of its hearing, with the number of that event.
    struct Heard {
        std::uint64_t number = 0;
        bool isDeafened = false;
    };
    std::map<CallPeer, Heard> heard_;
    // The last number given in this stay, when the device last sent the room something, by the
    // uptime, whether a `here` waits for more switches, is on its way, or has yet to go.
    std::uint64_t hereNumber_ = 0;
    std::chrono::milliseconds saidAt_{0};
    bool isGatheringHere_ = false;
    bool isSayingHere_ = false;
    bool isHereOwed_ = false;
    // By group, when the newest event of each device on record was sent.
    std::map<std::string, std::map<CallPeer, Timestamp>> hints_;
    bool isWatchingRecord_ = false;
    // Devices that said they left. A join of theirs that arrives late is not acted on.
    std::set<CallPeer> gone_;
    std::map<std::string, Members> members_;
    int nextEngineLink_ = 0;
    const std::unique_ptr<PauseWatch> pauses_;
    bool isStartingScreenShare_ = false;
    // A share that ended while it was starting is not shown as on.
    bool shareEndedWhileStarting_ = false;

    // Work that waits on the engine or the service runs on these, which the destructor waits for.
    std::unique_ptr<Tasks> tasks_;
    std::unique_ptr<Subscription> events_;
    std::unique_ptr<Subscription> engineUpdates_;
    std::unique_ptr<Subscription> screenUpdates_;
    std::unique_ptr<Subscription> choiceChanges_;
};

}  // namespace kannu
