#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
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
#include "kannu/guest_room.h"
#include "kannu/guest_room_transport.h"
#include "kannu/guest_signal.h"
#include "kannu/room_connection.h"

namespace kannu {

template <typename Peer>
class Chimes;
template <typename Value>
class Listeners;
class OneRoom;
class PauseWatch;
class RoomTurn;
class Tasks;

// The times GuestRoomCall waits, apart so that a test can shorten them.
struct GuestRoomTiming {
    // An event older or newer than this by its sender's clock is not acted on, a leave apart. For
    // a host a join, an offer and an answer may be GuestRoomEvent::hostAgeFactor times as far off.
    std::chrono::seconds maxEventAge{GuestRoomEvent::maxAge};
    // A link that has not connected within this time has failed. A host in the room for this long
    // has heard of the hosts that are there.
    std::chrono::milliseconds connectTimeout{30000};
    // A guest that has no connected link to a host for this long leaves.
    std::chrono::milliseconds hostlessTimeout{30000};
    // How often a device in the room looks whether the app was paused.
    std::chrono::milliseconds pauseCheck{5000};
    // A host says again no sooner that a guest that goes on was put out.
    std::chrono::milliseconds answerPause{5000};
    // Several who come, or go, within this time are one chime.
    std::chrono::milliseconds chimesApart{1000};
};

// One device in a guest room: the room it is in and its links to the other devices there. A
// device is the key it made when it joined. The app is always a host; the guest is what the page
// is, and here so that the rules can be run from both sides. src/docs/guest-rooms.md has the rules
// as the spec every platform follows, GuestRoomModel.swift on the Mac; where it says nothing,
// VoiceRoom's hold.
class GuestRoomCall {
public:
    enum class Role {
        // A device of a member of the group: it holds the room's key.
        host,
        guest,
    };

    // Why the device is out of a room it did not leave by itself.
    enum class Ending {
        // A host ended the room.
        ended,
        // A host put this device out.
        removed,
        // A guest heard no host for the time the rules give it.
        over,
    };

    struct Participant {
        // The device's key.
        std::string id;
        // The device's own claim, in one line. Empty while no join, offer or answer of its with a
        // name has arrived.
        std::optional<std::string> name;
        // Whether the device showed that it holds the room's key, as only members do.
        bool isHost = false;
        CallLinkState link = CallLinkState::connecting;
        // Whether a host silenced the device.
        bool isSilenced = false;
        // How loud this device plays them, in percent, see setVolume.
        int volume = CallChoices::normalVolume;

        bool operator==(const Participant&) const = default;
    };

    struct State {
        std::optional<GuestRoom> room;
        std::optional<Role> role;
        bool isJoining = false;
        // What the person chose for every room, in a room or not, see CallChoices.
        bool isMuted = false;
        bool isDeafened = false;
        // Whether a host silenced this device: the others do not play its sound.
        bool isSilenced = false;
        // Whether the person at this device is heard, by isMuted, isDeafened and the push-to-talk
        // key.
        Talking talking = Talking::open;
        // The other devices in the room.
        std::vector<Participant> participants;
        // How the call is, over all of them.
        RoomConnection connection = RoomConnection::alone;
        // Set when the room was left for another reason than leave or end here, until the next
        // join.
        std::optional<Ending> ending;
        // The key this device has in the room it is in.
        std::optional<std::string> deviceKey;
        // Whether leave() would end the room for everyone in it, as the last host's does.
        bool leavingEndsRoom = false;

        bool operator==(const State&) const = default;
    };

    using Timing = GuestRoomTiming;

    // A device keeps links to this many other devices.
    static constexpr std::size_t maxLinks = 8;
    // How many links it opens to one device within the time a link has to connect. An honest device
    // needs two: its offer and the one that crosses it.
    static constexpr std::size_t maxNewLinks = 8;

    // Milliseconds since 1970.
    using Clock = std::function<std::int64_t()>;
    using MakeId = std::function<std::string()>;
    using MakeKey = std::function<GuestKey()>;
    // Goes on while the computer sleeps, whatever its clock is set to.
    using Uptime = std::function<std::chrono::milliseconds()>;

    // Follows the engine from here on. An empty clock reads the system's, an empty makeId gives
    // CallSignal::randomId, an empty makeKey GuestKey::make and an empty uptime the computer's.
    GuestRoomCall(std::shared_ptr<CallEngine> engine, GuestRoomTransportFactory makeTransport,
                  Timing timing = Timing(), Clock now = {}, MakeId makeId = {},
                  MakeKey makeKey = {}, Uptime uptime = {});
    // Leaves the room it is in, which waits for the leave to be sent.
    ~GuestRoomCall();

    GuestRoomCall(const GuestRoomCall&) = delete;
    GuestRoomCall& operator=(const GuestRoomCall&) = delete;

    // What it sent, received and dropped. The lines name a device by the first 8 digits of its
    // key.
    void setLog(std::function<void(const std::string&)> log);
    // Called with the room and the reason whenever ending is set, on a thread of the room's own
    // and without its lock, so it may call the room.
    void setOnEnding(std::function<void(const GuestRoom&, Ending)> onEnding);
    // What the person chose for their calls, followed from here on. Set before the first join, and
    // shared with the voice room.
    void setChoices(std::shared_ptr<CallChoices> choices);
    // The choices it follows, which its mute and deafen buttons change.
    std::shared_ptr<CallChoices> choices();

    State state();
    // For the bar that shows how loud the microphone is, read as often as it is drawn.
    MicrophoneLevel microphone();
    // Every change of the state. The handler runs under the room's lock: it must not call the
    // room.
    std::unique_ptr<Subscription> changes(std::function<void(const State&)> onChange);

    // Enters a room under a new key, leaving the room it is in first. A host needs the room's
    // key; name is cut to what an event may carry. Blocks until one relay took the join, and
    // throws Error when none did or the engine could not start. Returns without the room once
    // another was asked for, or this one was left. With a turn, whoever took it sees to the
    // room before. isMaker says that this device made the room.
    void join(const GuestRoom& room, Role role, const std::string& name,
              std::shared_ptr<RoomTurn> turn = nullptr, bool isMaker = false);
    // Leaves the room. A host that knows of no other host there ends the room instead, and the
    // answer is true, when it made the room or a relay took its join as long ago as a link may
    // take. After a pause, and once it lost another host or its last link, only the join it then
    // says again counts, for the maker too. One whose join no relay took yet only leaves. The
    // state's leavingEndsRoom says which it will be.
    bool leave();
    // Ends the room for every device in it. Only a host can. The maker whose join no relay took yet
    // only leaves.
    void end();
    // The same for the room joined with that turn alone. whenEnds runs when that ends the room,
    // before the last signal, which may wait for the relays.
    bool leave(const RoomTurn& turn, const std::function<void()>& whenEnds = {});
    void end(const RoomTurn& turn, const std::function<void()>& whenEnds = {});
    // Never ends the room, whoever is left in it.
    void leaveOnly(const RoomTurn& turn);
    // How loud this device plays another one, from 0 to CallChoices::maxVolume percent. It holds
    // for the stay, since the other one's key does. Does not wait for the engine.
    void setVolume(const std::string& device, int percent);
    // Puts a guest out: every device closes its link to it. Only a host can, and never against
    // a host. Throws Error when no relay took the event.
    void remove(const std::string& device);
    // Stops every device playing a guest's sound, or lets it be heard again. Only a host can,
    // and never against a host. Throws Error when no relay took the event.
    void setSilenced(bool isSilenced, const std::string& device) {
        silencing(isSilenced, device)();
    }

    // The same in two parts, for a caller that may not block and whose calls must count in their
    // order: the choice is taken at once, and what is returned, which must be run, blocks.
    [[nodiscard]] std::function<void()> silencing(bool isSilenced, const std::string& device);

private:
    struct Link {
        enum class Phase { offering, answering, established };

        std::string id;
        // What the engine calls it. Never taken from an event.
        std::string engineId;
        Phase phase = Phase::offering;
        // Whether this device offered it. Set as the link is made, and the phase then moves on.
        bool isOwn = phase == Phase::offering;
        CallLinkState state = CallLinkState::connecting;
        bool hasConnected = false;
        // Whether a join over this dead link had this host say its decisions again.
        bool wasToldAgain = false;

        // Whether it carries sound or is being opened. One that lost its packets does not count.
        bool isAlive() const {
            return state == CallLinkState::connected ||
                   (state == CallLinkState::connecting && !hasConnected);
        }
    };

    // The newest mute this device took or made for a device.
    struct Decision {
        bool on = false;
        std::int64_t at = 0;
    };

    // What is left of a departure once the room's state is cleared: the last signal, the engine
    // and the transport, all done without the lock.
    struct Departure {
        GuestRoom room;
        std::optional<GuestSignal> signal;
        GuestKey key;
        std::optional<GuestHostProof> proof;
        std::int64_t at = 0;
        std::shared_ptr<GuestRoomTransport> transport;
        std::shared_ptr<RoomTurn> turn;
        std::optional<Ending> ending;
    };

    // Called without the lock.
    void receive(const GuestRoomEvent& event, std::uint64_t stay);
    void send(const GuestSignal& signal, std::uint64_t stay);
    // A turn of null is any.
    bool leaveRoom(const RoomTurn* turn, const std::function<void()>& whenEnds,
                   bool mayEnd = true);
    void endRoom(const RoomTurn* turn, const std::function<void()>& whenEnds);
    void finish(Departure departure, const std::function<void()>& whenEnds = {});
    void stopEngine(RoomTurn& turn);
    // Tells the engine whether to play the link to peer, as the newest decision has it and whether
    // the person is deafened.
    void syncPlaying(const std::string& peer);
    // The same for how loud.
    void syncVolume(const std::string& peer);
    // Tells the engine whether the microphone is closed.
    void syncMicrophone();
    // Takes over the newest choices.
    void follow();
    std::optional<GuestSignal> nextToTell(std::uint64_t stay, std::string& last);
    void apply(const CallLinkUpdate& update);

    // Called with the lock held.
    std::optional<Departure> take(const GuestSignal& signal, const std::string& sender,
                                  std::int64_t createdAt);
    std::optional<Departure> depart(std::optional<GuestSignal> signal,
                                    std::optional<Ending> ending);
    bool endsByLeaving() const;
    bool namesAHost(const std::string& device) const;
    bool hasRoom(const std::string& peer) const;
    bool isSilenced(const std::string& device) const;
    bool takes(const GuestSignal& mute);
    void drop(const std::string& device);
    void silence(const std::string& device);
    void learn(const std::string& name, const std::string& device);
    void tellDecisions();
    void tell(const std::string& device);
    // How long the next answer to a device that was put out still has to wait.
    std::chrono::milliseconds answerWait(const std::string& device) const;
    void answerLater(const std::string& device);
    // Whether the join may have to be said again, as after a pause.
    bool look();
    void waitForHosts();
    // Says the join again after a pause, unless every link lives, and after a lost link.
    void watchForPauses();
    bool mayOpen(const std::string& peer);
    void startOffer(const std::string& peer);
    void receiveOffer(const std::string& sdp, const std::string& linkId, const std::string& peer,
                      const std::string& me);
    void receiveAnswer(const std::string& sdp, const std::string& linkId, const std::string& peer);
    void open(const Link& link, const std::string& peer);
    void negotiate(const Link& link, const std::string& peer,
                   std::function<GuestSignal()> describe);
    void fail(const std::string& engineId);
    void lose(const std::string& peer, const Link& link);
    void closeLink(const std::string& peer);
    // Closes the link to a device that is in the room no more.
    void part(const std::string& peer);
    void play(std::optional<CallChime> chime);
    int volume(const std::string& device) const;
    void publish();
    void watchHosts();
    void note(const std::string& line);

    const std::shared_ptr<CallEngine> engine_;
    const GuestRoomTransportFactory makeTransport_;
    const Timing timing_;
    const Clock now_;
    const MakeId makeId_;
    const MakeKey makeKey_;
    const std::shared_ptr<Listeners<State>> listeners_;
    // Gives the turn of a join that brings none.
    const std::shared_ptr<OneRoom> ownRoom_;

    std::mutex logMutex_;
    std::function<void(const std::string&)> log_;
    std::mutex endingMutex_;
    std::function<void(const GuestRoom&, Ending)> onEnding_;
    // Held from reading a decision to the engine's answer, so the newest decision is the last
    // one the engine hears.
    std::mutex playingMutex_;
    // The same for whether this device's microphone is closed, and for the volumes.
    std::mutex mutingMutex_;
    std::mutex volumeMutex_;

    std::mutex mutex_;
    State state_;
    // Which stay in a room the device is in, 0 when it is in none.
    std::uint64_t stay_ = 0;
    std::uint64_t stays_ = 0;
    // The newest join's turn, and that of the stay.
    std::shared_ptr<RoomTurn> asked_;
    std::shared_ptr<RoomTurn> turn_;
    // Whether a relay took the stay's join.
    bool hasJoined_ = false;
    bool isMaker_ = false;
    // When a host that still knows of no other one is the only one, by the computer's uptime. Empty
    // while a relay has yet to take its join, or the one it says again.
    std::optional<std::chrono::milliseconds> aloneFrom_;
    // Whether this host lost a link that has it say its join again.
    bool hasLostLink_ = false;
    // The name the device sends in its join, its offers and its answers.
    std::string name_;
    std::optional<GuestKey> key_;
    std::optional<GuestHostProof> proof_;
    std::shared_ptr<GuestRoomTransport> transport_;
    std::set<std::string> ownKeys_;
    std::map<std::string, Link> links_;
    // How many links this device opened to each within the time a link has to connect.
    std::map<std::string, std::size_t> opened_;
    std::map<std::string, std::string> names_;
    // Without those at the normal volume.
    std::map<std::string, int> volumes_;
    std::shared_ptr<CallChoices> choices_;
    // The choice that the engine was last asked to follow. The state may be ahead of it.
    // The choices as follow() last found them.
    CallChoices::State followed_;
    const std::unique_ptr<Chimes<std::string>> chimes_;
    std::set<std::string> hosts_;
    // The hosts among them that are in the room: heard from, and neither gone nor lost with a link
    // that had connected.
    std::set<std::string> hostsHere_;
    // Devices that said they left. Nothing they send after it is acted on, but a host's decisions.
    std::set<std::string> gone_;
    // Devices a host put out. Nothing of theirs is acted on, but a host says so again.
    std::set<std::string> removed_;
    // When this host last said so to each that went on, by the computer's uptime.
    std::map<std::string, std::chrono::milliseconds> answered_;
    std::map<std::string, Decision> decisions_;
    // Devices this host said its decisions to at their first event.
    std::set<std::string> told_;
    // Devices the room is still to be told of, and whether a thread is at it.
    std::set<std::string> toTell_;
    bool isTelling_ = false;
    int nextEngineLink_ = 0;
    const std::unique_ptr<PauseWatch> pauses_;
    bool isWatchingHosts_ = false;
    std::uint64_t hostWatch_ = 0;

    std::unique_ptr<Tasks> tasks_;
    std::unique_ptr<Subscription> engineUpdates_;
    std::unique_ptr<Subscription> choiceChanges_;
};

}  // namespace kannu
