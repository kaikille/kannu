#include <gtest/gtest.h>

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <functional>
#include <set>
#include <thread>

#include "fake_call_engine.h"
#include "generated_screen_source.h"
#include "kannu/kannu_client.h"
#include "kannu/voice_room.h"
#include "kannu/webrtc_call_engine.h"
#include "marmot_client.h"
#include "memory_secret_store.h"
#include "nsec.h"
#include "relay_test_support.h"
#include "storage_files.h"
#include "temporary_folder.h"

// Talks to the public relays in Configuration::defaultRelays(), so it runs only when
// KANNU_RELAY_TESTS=1 is in the environment. KANNU_TEST_RELAYS, a comma-separated list, tries
// other relays instead. Every key is made here, kept in memory and thrown away; the accounts
// publish only the default profile Marmot C makes for a new identity.
namespace kannu {

void PrintTo(const MemberOutcome& outcome, std::ostream* out) {
    static constexpr const char* names[] = {"added", "notReachable", "needsAppUpdate",
                                            "noInboxRelay", "lookupIncomplete"};
    *out << outcome.id.substr(0, 8) << " " << names[int(outcome.status)];
}

namespace {

namespace fs = std::filesystem;

using test::Collected;
using test::configuration;
using test::Latest;
using test::published;
using test::shortToken;
using test::StageLog;
using test::TimedOut;
using test::waitUntil;

const std::string* textOf(const MessageContent& content) {
    return std::get_if<std::string>(&content);
}

// Both accounts join the group's voice room. The signalling goes through the group over the
// relays; the engines run without an audio device and link over loopback, as both are in this
// process.
void voiceRoom(KannuClient& alice, KannuClient& bob, const Account& aliceAccount,
               const Account& bobAccount, const std::string& groupId, const StageLog& log) {
    Collected ownEvents;
    auto ownFeed = alice.groupEvents([&](const GroupEvent& event) { ownEvents.add(event); });

    WebRTCCallEngine::Options options;
    options.stunServers = {};
    options.audio = WebRTCCallEngine::Options::Audio::silent;
    options.loopbackOnly = true;
    options.screen = nullptr;
    auto bobEngine = std::make_shared<WebRTCCallEngine>(options);
    options.screen =
        std::make_shared<test::GeneratedScreenSource>(test::GeneratedScreenSource::Script::moving);
    auto aliceEngine = std::make_shared<WebRTCCallEngine>(options);
    // The rooms follow the clients' event streams, which KannuClient shares; they hold no
    // ownership of the clients.
    std::shared_ptr<ChatService> aliceService(&alice, [](ChatService*) {});
    std::shared_ptr<ChatService> bobService(&bob, [](ChatService*) {});
    VoiceRoom aliceRoom(aliceAccount, aliceService, aliceEngine);
    VoiceRoom bobRoom(bobAccount, bobService, bobEngine);
    aliceRoom.setLog([&](const std::string& line) { log.stage("Alice's room: " + line); });
    bobRoom.setLog([&](const std::string& line) { log.stage("Bob's room: " + line); });

    aliceRoom.join(groupId);
    EXPECT_EQ(aliceRoom.state().joinedGroupId, std::optional<std::string>(groupId));
    waitUntil("Bob's device sees Alice in the voice room", [&] {
        const auto seen = bobRoom.state().seen;
        auto found = seen.find(groupId);
        return found != seen.end() && found->second.size() == 1 &&
               found->second.front().id.accountId == aliceAccount.id;
    });
    log.stage("Alice joined the voice room and Bob's device saw it");

    bobRoom.join(groupId);
    EXPECT_EQ(bobRoom.state().joinedGroupId, std::optional<std::string>(groupId));
    log.stage("Bob joined the voice room");
    auto links = [](VoiceRoom& room) {
        std::vector<std::optional<CallLinkState>> states;
        for (const auto& participant : room.state().participants) states.push_back(participant.link);
        return states;
    };
    const std::vector<std::optional<CallLinkState>> connected{CallLinkState::connected};
    waitUntil("both devices report the link connected",
              [&] { return links(aliceRoom) == connected && links(bobRoom) == connected; });
    log.stage("offer and answer crossed the relays and both devices report the link connected");
    ASSERT_EQ(aliceRoom.state().participants.size(), 1u);
    ASSERT_EQ(bobRoom.state().participants.size(), 1u);
    EXPECT_EQ(aliceRoom.state().participants.front().id.accountId, bobAccount.id);
    EXPECT_EQ(bobRoom.state().participants.front().id.accountId, aliceAccount.id);
    EXPECT_FALSE(aliceRoom.state().participants.front().name.value_or("").empty());

    ASSERT_EQ(aliceEngine->openLinks().size(), 1u);
    ASSERT_EQ(bobEngine->openLinks().size(), 1u);
    const std::string aliceLink = aliceEngine->openLinks().front();
    const std::string bobLink = bobEngine->openLinks().front();
    auto received = [](WebRTCCallEngine& engine, const std::string& link) {
        auto counters = engine.audioCounters(link);
        return counters ? counters->packetsReceived : 0;
    };
    waitUntil("audio packets arrive at both devices", [&] {
        return received(*aliceEngine, aliceLink) > 20 && received(*bobEngine, bobLink) > 20;
    });
    log.stage("audio packets arrive at both devices");
    bool echoed = false;
    for (const auto& event : ownEvents.values()) {
        const auto* message = std::get_if<GroupMessage>(&event.payload);
        if (message && message->kind == CallSignal::joinKind &&
            message->senderId == aliceAccount.id)
            echoed = true;
    }
    log.stage(std::string("Marmot handed Alice's device its own join back: ") +
              (echoed ? "true" : "false"));

    aliceRoom.startScreenShare();
    EXPECT_TRUE(aliceRoom.state().isSharingScreen);
    waitUntil("Bob's device sees that Alice shares", [&] {
        const auto participants = bobRoom.state().participants;
        return participants.size() == 1 && participants.front().isSharingScreen;
    });
    EXPECT_FALSE(bobRoom.state().watchedScreen);
    bobRoom.watchScreen(bobRoom.state().participants.front().id);
    EXPECT_TRUE(bobRoom.state().watchedScreen && bobRoom.state().isWatchedScreenOn);
    log.stage("Alice shares a screen and Bob watches it");
    aliceRoom.stopScreenShare();
    waitUntil("Bob no longer watches once Alice stopped",
              [&] { return !bobRoom.state().watchedScreen; });
    log.stage("Alice stopped sharing and the screen went off at Bob's device");

    bobRoom.choices()->setDeafened(true);
    const auto showsBob = [&](bool isDeafened) {
        const auto participants = aliceRoom.state().participants;
        return participants.size() == 1 && participants.front().isDeafened == isDeafened;
    };
    waitUntil("Alice's device shows Bob deafened", [&] { return showsBob(true); });
    bobRoom.choices()->setDeafened(false);
    waitUntil("Alice's device shows Bob hearing again", [&] { return showsBob(false); });
    log.stage("Bob deafened himself and heard again, and Alice's device showed both");

    bobRoom.leave();
    waitUntil("Alice's device sees Bob leave",
              [&] { return aliceRoom.state().participants.empty(); });
    log.stage("Bob left and Alice's device dropped the link");
    aliceRoom.leave();
}

bool reads(const std::optional<Conversation>& view, const std::string& text,
           const std::string& sender) {
    if (!view) return false;
    for (const auto& message : view->messages) {
        const auto* shown = textOf(message.content);
        if (shown && *shown == text && message.senderId == sender && !message.isOwn) return true;
    }
    return false;
}

TEST(RelayIntegration, twoAccountsChatInAGroup) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";

    test::TemporaryFolder folder;
    StageLog log;
    KannuClient alice(configuration(folder, "alice"), std::make_shared<test::MemorySecretStore>());
    KannuClient bob(configuration(folder, "bob"), std::make_shared<test::MemorySecretStore>());
    alice.setLog([&](const std::string& line) { log.stage("Alice's Marmot: " + line); });
    bob.setLog([&](const std::string& line) { log.stage("Bob's Marmot: " + line); });
    alice.start();
    bob.start();
    const Account aliceAccount = alice.createAccount();
    const Account bobAccount = bob.createAccount();
    log.stage("both accounts created on this device");

    published(log, alice, aliceAccount, "Alice");
    published(log, bob, bobAccount, "Bob");
    log.stage("both accounts published their relay lists and KeyPackage");

    Latest<std::vector<Chat>> bobChats;
    auto bobChatFeed = bob.chats(
        bobAccount, [&](std::vector<Chat> chats) { bobChats.set(std::move(chats)); },
        [&](const Error& error) {
            log.stage(std::string("Bob's chat list failed: ") + error.what());
        });
    Collected bobEvents;
    auto bobEventFeed = bob.groupEvents([&](const GroupEvent& event) { bobEvents.add(event); });

    const GroupCreation creation = alice.createGroup("Kannu relay test", {}, aliceAccount);
    ASSERT_TRUE(creation.groupId);
    const std::string groupId = *creation.groupId;
    const Member invitee = alice.resolveMember(bobAccount.npub);
    EXPECT_EQ(invitee.id, bobAccount.id);
    const auto outcomes = alice.invite({invitee}, groupId, aliceAccount);
    ASSERT_EQ(outcomes,
              (std::vector<MemberOutcome>{{bobAccount.id, MemberOutcome::Status::added}}));
    log.stage("Alice created the group and invited Bob by npub");

    auto bobHas = [&](bool invitation) {
        auto chats = bobChats.get();
        if (!chats) return false;
        for (const auto& chat : *chats)
            if (chat.id == groupId && chat.isInvitation == invitation) return true;
        return false;
    };
    waitUntil("Bob sees the invitation", [&] { return bobHas(true); });
    log.stage("Bob's chat list shows the invitation");
    bob.acceptInvitation(groupId, bobAccount);
    waitUntil("Bob's chat list shows the group as joined", [&] { return bobHas(false); });
    log.stage("Bob accepted");

    Latest<Conversation> aliceView;
    Latest<Conversation> bobView;
    auto aliceFeed = alice.conversation(
        groupId, aliceAccount, [&](Conversation next) { aliceView.set(std::move(next)); }, {});
    auto bobFeed = bob.conversation(
        groupId, bobAccount, [&](Conversation next) { bobView.set(std::move(next)); }, {});
    waitUntil("both may send", [&] {
        auto atAlice = aliceView.get();
        auto atBob = bobView.get();
        return atAlice && atAlice->canSend && atBob && atBob->canSend;
    });

    const std::string fromAlice = "Moi Bob " + shortToken();
    alice.sendText(fromAlice, groupId, aliceAccount);
    waitUntil("Bob reads Alice's message",
              [&] { return reads(bobView.get(), fromAlice, aliceAccount.id); });
    log.stage("Alice's text reached Bob");

    // Marmot orders a chat by whole seconds, and two messages of one second showed in either
    // order, so Bob's reply waits for the next second to be the newest.
    Timestamp aliceSentAt = 0;
    if (const auto received = bobView.get())
        for (const auto& message : received->messages)
            if (const auto* shown = textOf(message.content); shown && *shown == fromAlice)
                aliceSentAt = message.sentAt;
    while (static_cast<Timestamp>(std::time(nullptr)) <= aliceSentAt)
        std::this_thread::sleep_for(std::chrono::milliseconds(50));

    const std::string fromBob = "Moi Alice " + shortToken();
    bob.sendText(fromBob, groupId, bobAccount);
    waitUntil("Alice reads Bob's message",
              [&] { return reads(aliceView.get(), fromBob, bobAccount.id); });
    log.stage("Bob's text reached Alice");

    waitUntil("Alice's own message is marked sent", [&] {
        auto view = aliceView.get();
        if (!view) return false;
        for (const auto& message : view->messages) {
            const auto* shown = textOf(message.content);
            if (shown && *shown == fromAlice && message.delivery == Delivery::sent) return true;
        }
        return false;
    });
    std::string lastPreview = "no chat list";
    try {
        waitUntil("Bob's chat list previews the newest message", [&] {
            auto chats = bobChats.get();
            if (!chats) return false;
            lastPreview = "no preview";
            for (const auto& chat : *chats) {
                if (chat.id != groupId || !chat.preview) continue;
                const auto* shown = textOf(chat.preview->content);
                lastPreview = (shown ? "\"" + *shown + "\"" : "not text") + " sent at " +
                              std::to_string(chat.preview->sentAt);
                return shown && *shown == fromBob;
            }
            return false;
        });
    } catch (const TimedOut&) {
        std::string times;
        if (auto view = bobView.get())
            for (const auto& message : view->messages)
                if (const auto* shown = textOf(message.content))
                    times += " \"" + *shown + "\" at " + std::to_string(message.sentAt) + ";";
        log.stage("Bob's chat list last previewed " + lastPreview + ". Bob's chat holds" + times);
        throw;
    }

    // What voice, screen sharing and the map will use: an app-defined event in the group.
    const std::uint64_t customKind = 4242;
    const std::string probe = "{\"probe\":true}";
    alice.sendGroupEvent(customKind, probe, {{"t", "kannu-test"}}, groupId, aliceAccount);
    waitUntil("Bob's event stream delivers the app-defined event", [&] {
        auto events = bobEvents.values();
        for (const auto& event : events) {
            const auto* message = std::get_if<GroupMessage>(&event.payload);
            if (event.groupId == groupId && message && message->kind == customKind &&
                message->content == probe && message->senderId == aliceAccount.id) {
                for (const auto& tag : message->tags)
                    if (tag == std::vector<std::string>{"t", "kannu-test"}) return true;
            }
        }
        return false;
    });
    log.stage("an app-defined event reached Bob's group event stream");
    bool chatInStream = false;
    for (const auto& event : bobEvents.values()) {
        const auto* message = std::get_if<GroupMessage>(&event.payload);
        if (message && message->kind == GroupMessage::chatKind && message->content == fromAlice)
            chatInStream = true;
    }
    EXPECT_TRUE(chatInStream);
    auto view = bobView.get();
    ASSERT_TRUE(view);
    for (const auto& message : view->messages) {
        const auto* shown = textOf(message.content);
        EXPECT_FALSE(shown && *shown == probe);
    }

    std::set<std::string> memberIds;
    for (const auto& member : bob.members(groupId, bobAccount)) memberIds.insert(member.id);
    EXPECT_EQ(memberIds, (std::set<std::string>{aliceAccount.id, bobAccount.id}));
    log.stage("Bob's device lists both accounts as members");

    voiceRoom(alice, bob, aliceAccount, bobAccount, groupId, log);
    view = bobView.get();
    ASSERT_TRUE(view);
    for (const auto& message : view->messages) {
        const auto* shown = textOf(message.content);
        EXPECT_FALSE(shown && shown->find("\"session\"") != std::string::npos);
    }

    aliceFeed.reset();
    bobFeed.reset();
    bobChatFeed.reset();
    bobEventFeed.reset();
    alice.close();
    bob.close();
}

std::string describe(const SignInProgress::Step& step, const SignInProgress& progress) {
    static constexpr const char* kinds[] = {"profile", "follows", "relays", "inboxRelays",
                                            "deviceNotice", "keyPackage"};
    static constexpr const char* statuses[] = {"pending", "checking", "passed",
                                               "needsInput", "failed", "skipped"};
    static constexpr const char* actions[] = {"retry", "continueWithout", "useRecommendedRelays",
                                              "continueAnyway"};
    static constexpr const char* problems[] = {"missing", "unreachable", "refused", "invalid",
                                               "other"};
    static constexpr const char* devices[] = {"noneFound", "possible", "unknown"};
    std::string text = std::string("stopped at ") + kinds[int(step.kind)] + " (" +
                       statuses[int(step.status)] + "), offered";
    for (auto action : step.actions) text += std::string(" ") + actions[int(action)];
    text += ", problems";
    for (auto problem : step.problems) text += std::string(" ") + problems[int(problem)];
    text += ", other devices ";
    text += progress.otherDevices ? devices[int(*progress.otherDevices)] : "none";
    return text;
}

// Signs in with the key, answers each step that stops it and gives back the answers.
std::vector<SignInCommand> signIn(KannuClient& client, const std::string& key,
                                  const StageLog& log) {
    SignInProgress progress = client.beginSignIn(key);
    std::vector<SignInCommand> answers;
    for (int round = 0; round < 12 && !progress.isReady; ++round) {
        progress = client.continueSignIn(progress.accountId);
        if (progress.isReady) break;
        const SignInProgress::Step* stopped = nullptr;
        for (const auto& step : progress.steps)
            if (step.status == SignInProgress::Status::needsInput ||
                step.status == SignInProgress::Status::failed) {
                stopped = &step;
                break;
            }
        if (!stopped) continue;
        log.stage(describe(*stopped, progress));
        auto offers = [&](SignInProgress::Action action) {
            return std::find(stopped->actions.begin(), stopped->actions.end(), action) !=
                   stopped->actions.end();
        };
        SignInCommand answer;
        if (offers(SignInProgress::Action::continueAnyway))
            answer = {SignInCommand::Kind::acknowledgeDeviceNotice, stopped->kind};
        else if (offers(SignInProgress::Action::continueWithout))
            answer = {SignInCommand::Kind::continueWithout, stopped->kind};
        else if (offers(SignInProgress::Action::retry))
            answer = {SignInCommand::Kind::retry, stopped->kind};
        else {
            ADD_FAILURE() << "no action Kannu supports at this step";
            break;
        }
        answers.push_back(answer);
        progress = client.performSignIn(answer, progress);
    }
    EXPECT_TRUE(progress.isReady);
    return answers;
}

TEST(RelayIntegration, anExistingKeySignsInAndACancelledSignInLeavesNothing) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";

    test::TemporaryFolder folder;
    StageLog log;

    // The "other device" makes the key and publishes it; the test reads the key from the
    // in-memory store that device was given.
    std::string secretKey;
    std::string madeId;
    std::vector<std::string> madeTexts;
    {
        auto originStore = std::make_shared<test::MemorySecretStore>();
        KannuClient origin(configuration(folder, "origin"), originStore);
        origin.setLog([&](const std::string& line) { log.stage("origin's Marmot: " + line); });
        origin.start();
        const Account made = origin.createAccount();
        madeId = made.id;
        madeTexts = {made.id, made.npub, made.displayName};
        published(log, origin, made, "the origin");
        const auto hex = originStore->secretKeyHex(made.id);
        ASSERT_TRUE(hex);
        secretKey = test::nsec(*hex);
        origin.close();
    }
    log.stage("a throwaway key exists on the relays");

    {
        auto cancelledStore = std::make_shared<test::MemorySecretStore>();
        KannuClient cancelled(configuration(folder, "cancelled"), cancelledStore);
        cancelled.start();
        const SignInProgress begun = cancelled.beginSignIn(secretKey);
        EXPECT_EQ(begun.accountId, madeId);
        // The checks read the account's profile, and Marmot keeps it.
        cancelled.continueSignIn(begun.accountId);
        cancelled.cancelSignIn(begun.accountId);
        EXPECT_TRUE(cancelled.accounts().empty());
        EXPECT_EQ(cancelledStore->count(), 0u);
        cancelled.close();
        const fs::path root = folder.path() / "cancelled";
        EXPECT_FALSE(test::filesNaming(root, madeTexts).empty());
        KannuClient(configuration(folder, "cancelled"), cancelledStore).close();
        EXPECT_EQ(test::filesNaming(root, madeTexts), std::vector<std::string>());
    }
    log.stage("a cancelled sign-in left no account, no key and no name");

    KannuClient client(configuration(folder, "second"), std::make_shared<test::MemorySecretStore>());
    client.setLog([&](const std::string& line) { log.stage("second device's Marmot: " + line); });
    client.start();
    const std::vector<SignInCommand> answers = signIn(client, secretKey, log);
    EXPECT_NE(std::find(answers.begin(), answers.end(),
                        SignInCommand{SignInCommand::Kind::acknowledgeDeviceNotice,
                                      SignInProgress::StepKind::deviceNotice}),
              answers.end());
    std::vector<std::string> ids;
    for (const auto& account : client.accounts()) ids.push_back(account.id);
    EXPECT_EQ(ids, std::vector<std::string>{madeId});
    EXPECT_FALSE(client.pendingSignIn(madeId));
    log.stage("the key signed in on a second root after " + std::to_string(answers.size()) +
              " answers");
    client.close();
}

// A client with a storage and a key store of its own, which a test can close and open again.
struct Device {
    Device(const test::TemporaryFolder& folder, const std::string& name,
           const std::string& relay = {})
        : configuration(test::configuration(folder, name)),
          store(std::make_shared<test::MemorySecretStore>()) {
        if (!relay.empty()) {
            configuration.relays = {relay};
            configuration.inboxRelays = {relay};
            configuration.discoveryRelays = {relay};
        }
        open();
    }

    void open() {
        client = std::make_unique<KannuClient>(configuration, store);
        client->start();
    }
    void close() {
        feed.reset();
        client->close();
        client.reset();
    }

    // Marmot's first answer can be an empty list, so the feed stays open as in the app.
    bool lists(const std::string& groupId, const Account& account, bool asInvitation) {
        if (!feed)
            feed = client->chats(
                account, [this](std::vector<Chat> next) { chats.set(std::move(next)); }, {});
        for (const auto& chat : chats.get().value_or(std::vector<Chat>()))
            if (chat.id == groupId && chat.isInvitation == asInvitation) return true;
        return false;
    }

    std::set<std::string> memberIds(const std::string& groupId, const Account& account) {
        std::set<std::string> ids;
        for (const auto& member : client->members(groupId, account)) ids.insert(member.id);
        return ids;
    }

    Configuration configuration;
    std::shared_ptr<test::MemorySecretStore> store;
    std::unique_ptr<KannuClient> client;
    Latest<std::vector<Chat>> chats;
    std::unique_ptr<Subscription> feed;
};

// A group of the first device's account that the others were invited to and accepted.
std::string groupOf(Device& creator, const Account& account,
                    const std::vector<std::pair<Device*, Account>>& others) {
    const auto creation = creator.client->createGroup("Kannu relay test", {}, account);
    const std::string groupId = creation.groupId.value();
    std::set<std::string> invited;
    for (const auto& [device, other] : others) {
        if (invited.insert(other.id).second)
            EXPECT_EQ(creator.client->invite({creator.client->resolveMember(other.npub)}, groupId,
                                             account),
                      (std::vector<MemberOutcome>{{other.id, MemberOutcome::Status::added}}));
        waitUntil("an invitation arrives",
                  [&, d = device, a = other] { return d->lists(groupId, a, true); });
        device->client->acceptInvitation(groupId, other);
        waitUntil("an invitation is accepted",
                  [&, d = device, a = other] { return d->lists(groupId, a, false); });
    }
    return groupId;
}

// Kannu has no way to make an admin, so Marmot C does it while the device's client is closed.
void promote(Device& admin, const Account& account, const std::string& groupId,
             const Account& member, std::uint32_t devices) {
    admin.close();
    {
        test::MarmotCClient marmot(admin.configuration, admin.store);
        marmot.check(marmot_client_start(marmot.get()));
        MarmotGroupDetails* details = nullptr;
        marmot.check(marmot_group_details(marmot.get(), account.reference.c_str(),
                                          groupId.c_str(), &details));
        for (std::size_t i = 0; i < details->members_len; ++i)
            if (member.id == details->members[i].member_id_hex)
                EXPECT_EQ(details->members[i].device_count, devices);
        marmot_group_details_free(details);
        MarmotSendSummary* summary = nullptr;
        marmot.check(marmot_promote_admin(marmot.get(), account.reference.c_str(),
                                          groupId.c_str(), member.id.c_str(), &summary));
        marmot_send_summary_free(summary);
    }
    admin.open();
}

// Waits until the device has read that the account is an admin.
void awaitAdmin(Device& device, const Account& account, const std::string& groupId) {
    device.close();
    {
        test::MarmotCClient marmot(device.configuration, device.store);
        marmot.check(marmot_client_start(marmot.get()));
        waitUntil("the account knows that it is an admin", [&] {
            MarmotGroupDetails* details = nullptr;
            marmot.check(marmot_group_details(marmot.get(), account.reference.c_str(),
                                              groupId.c_str(), &details));
            bool isAdmin = false;
            for (std::size_t i = 0; i < details->members_len; ++i)
                if (account.id == details->members[i].member_id_hex)
                    isAdmin = details->members[i].is_admin;
            marmot_group_details_free(details);
            return isAdmin;
        });
    }
    device.open();
}

// Kannu has no way to take a member out either.
void remove(Device& admin, const Account& account, const std::string& groupId,
            const Account& member) {
    admin.close();
    {
        test::MarmotCClient marmot(admin.configuration, admin.store);
        marmot.check(marmot_client_start(marmot.get()));
        const char* id = member.id.c_str();
        MarmotSendSummary* summary = nullptr;
        marmot.check(marmot_remove_members(marmot.get(), account.reference.c_str(),
                                           groupId.c_str(), &id, 1, &summary));
        marmot_send_summary_free(summary);
    }
    admin.open();
}

// Alice made the group and Bob accepted its invitation, and neither opens the chat or writes in it.
TEST(RelayIntegration, messagesCountAsUnreadBeforeTheChatWasEverOpen) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";

    test::TemporaryFolder folder;
    StageLog log;
    Device alice(folder, "alice");
    Device bob(folder, "bob");
    Device carol(folder, "carol");
    const Account aliceAccount = alice.client->createAccount();
    const Account bobAccount = bob.client->createAccount();
    const Account carolAccount = carol.client->createAccount();
    published(log, *alice.client, aliceAccount, "Alice");
    published(log, *bob.client, bobAccount, "Bob");
    published(log, *carol.client, carolAccount, "Carol");
    const std::string groupId =
        groupOf(alice, aliceAccount, {{&carol, carolAccount}, {&bob, bobAccount}});

    Latest<std::vector<Chat>> aliceChats;
    Latest<std::vector<Chat>> bobChats;
    auto aliceFeed = alice.client->chats(
        aliceAccount, [&](std::vector<Chat> chats) { aliceChats.set(std::move(chats)); }, {});
    auto bobFeed = bob.client->chats(
        bobAccount, [&](std::vector<Chat> chats) { bobChats.set(std::move(chats)); }, {});
    const auto unread = [&](Latest<std::vector<Chat>>& chats) {
        const auto newest = chats.get();
        if (!newest) return -1;
        for (const auto& chat : *newest)
            if (chat.id == groupId) return chat.unreadCount;
        return -1;
    };
    waitUntil("both lists show the group",
              [&] { return unread(aliceChats) >= 0 && unread(bobChats) >= 0; });
    EXPECT_EQ(unread(aliceChats), 0);
    EXPECT_EQ(unread(bobChats), 0);

    // A message sent before Carol's device took in that Bob joined is one Bob cannot read.
    waitUntil("Carol's device knows that Bob joined", [&] {
        return carol.memberIds(groupId, carolAccount).contains(bobAccount.id);
    });
    carol.client->sendText("Moi", groupId, carolAccount);
    carol.client->sendText("Missä te olette?", groupId, carolAccount);
    waitUntil("the group's maker sees two unread messages", [&] { return unread(aliceChats) == 2; });
    waitUntil("the one who joined sees two unread messages", [&] { return unread(bobChats) == 2; });
}

TEST(RelayIntegration, textsFromBeforeAFullWindowOfEventsAreRead) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";
    if (!Configuration::isOnThisDevice(test::testRelays().front()))
        GTEST_SKIP() << "sends too much for a public relay";

    test::TemporaryFolder folder;
    StageLog log;
    Device alice(folder, "alice");
    Device bob(folder, "bob");
    const Account aliceAccount = alice.client->createAccount();
    const Account bobAccount = bob.client->createAccount();
    published(log, *alice.client, aliceAccount, "Alice");
    published(log, *bob.client, bobAccount, "Bob");
    const std::string groupId = groupOf(alice, aliceAccount, {{&bob, bobAccount}});

    // Marmot orders messages by the second they were sent.
    const auto nextSecond = [] { std::this_thread::sleep_for(std::chrono::milliseconds(1100)); };
    std::vector<std::string> texts;
    for (int i = 0; i < 5; ++i) {
        texts.push_back("text " + std::to_string(i));
        bob.client->sendText(texts.back(), groupId, bobAccount);
    }
    nextSecond();
    for (int i = 0; i < 230; ++i)
        alice.client->sendGroupEvent(4242, std::to_string(i), {}, groupId, aliceAccount);
    log.stage("sent five texts and then 230 events");

    Latest<Conversation> view;
    auto feed = alice.client->conversation(
        groupId, aliceAccount, [&](Conversation next) { view.set(std::move(next)); }, {});
    const auto shown = [&] {
        std::vector<std::string> found;
        for (const auto& message : view.get().value_or(Conversation()).messages)
            if (const auto* text = textOf(message.content)) found.push_back(*text);
        std::ranges::sort(found);
        return found;
    };
    waitUntil("the window opens on events alone",
              [&] { return view.get() && view.get()->hasOlder && shown().empty(); });
    while (alice.client->loadOlder(groupId, aliceAccount)) {}
    waitUntil("the texts are there", [&] { return shown() == texts; });
    EXPECT_FALSE(view.get()->hasOlder);
    log.stage("read back to the first message");

    // A row from before the window changes in the store.
    const auto messages = view.get()->messages;
    const auto first = std::ranges::find_if(messages, [&](const ChatMessage& message) {
        const auto* text = textOf(message.content);
        return text && *text == texts.front();
    });
    ASSERT_NE(first, messages.end());
    bob.close();
    {
        test::MarmotCClient marmot(bob.configuration, bob.store);
        marmot.check(marmot_client_start(marmot.get()));
        MarmotSendSummary* summary = nullptr;
        marmot.check(marmot_delete_message(marmot.get(), bobAccount.reference.c_str(),
                                           groupId.c_str(), first->id.c_str(), &summary));
        marmot_send_summary_free(summary);
    }
    texts.erase(texts.begin());
    waitUntil("the deleted text is gone", [&] {
        const auto now = view.get()->messages;
        const auto row = std::ranges::find(now, first->id, &ChatMessage::id);
        return row != now.end() && std::holds_alternative<DeletedMessage>(row->content);
    });
    EXPECT_EQ(shown(), texts);

    nextSecond();
    // New rows push others out of the window, which stay in the chat.
    for (int i = 0; i < 30; ++i) {
        texts.push_back("late " + std::to_string(i));
        alice.client->sendText(texts.back(), groupId, aliceAccount);
    }
    std::ranges::sort(texts);
    waitUntil("every text is shown once", [&] { return shown() == texts; });
    EXPECT_FALSE(view.get()->failure.has_value());
}

TEST(RelayIntegration, aMemberTakenOutOfTheGroupIsOutOfItsVoiceRoom) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";

    test::TemporaryFolder folder;
    StageLog log;
    Device alice(folder, "alice");
    Device bob(folder, "bob");
    Device carol(folder, "carol");
    const Account aliceAccount = alice.client->createAccount();
    const Account bobAccount = bob.client->createAccount();
    const Account carolAccount = carol.client->createAccount();
    published(log, *alice.client, aliceAccount, "Alice");
    published(log, *bob.client, bobAccount, "Bob");
    published(log, *carol.client, carolAccount, "Carol");
    const std::string groupId =
        groupOf(alice, aliceAccount, {{&bob, bobAccount}, {&carol, carolAccount}});

    const auto bobEngine = std::make_shared<test::FakeCallEngine>();
    const auto carolEngine = std::make_shared<test::FakeCallEngine>();
    const auto serviceOf = [](Device& device) {
        return std::shared_ptr<ChatService>(device.client.get(), [](ChatService*) {});
    };
    VoiceRoom bobRoom(bobAccount, serviceOf(bob), bobEngine);
    VoiceRoom carolRoom(carolAccount, serviceOf(carol), carolEngine);
    bobRoom.setLog([&](const std::string& line) { log.stage("Bob's room: " + line); });
    carolRoom.setLog([&](const std::string& line) { log.stage("Carol's room: " + line); });
    bobRoom.join(groupId);
    carolRoom.join(groupId);
    // Both can offer at the same moment, and then one answers in place of its own offer.
    const auto linkOf = [](test::FakeCallEngine& engine) {
        const auto answered = engine.answered();
        return answered.empty() ? engine.offered().back() : answered.back().first;
    };
    waitUntil("one device has the other's answer", [&] {
        return !bobEngine->accepted().empty() || !carolEngine->accepted().empty();
    });
    bobEngine->report(CallLinkState::connected, linkOf(*bobEngine));
    carolEngine->report(CallLinkState::connected, linkOf(*carolEngine));
    const auto isLinked = [](VoiceRoom& room) {
        const auto participants = room.state().participants;
        return participants.size() == 1 && participants[0].link == CallLinkState::connected;
    };
    ASSERT_TRUE(isLinked(bobRoom));
    ASSERT_TRUE(isLinked(carolRoom));
    log.stage("Bob and Carol are in the voice room, linked");

    remove(alice, aliceAccount, groupId, bobAccount);
    log.stage("Alice took Bob out of the group");
    const auto happens = [](const std::function<bool()>& condition) {
        try {
            waitUntil("", condition, std::chrono::seconds(20));
            return true;
        } catch (const TimedOut&) {
            return false;
        }
    };
    EXPECT_TRUE(happens([&] {
        const auto closed = carolEngine->closed();
        return carolRoom.state().participants.empty() &&
               std::find(closed.begin(), closed.end(), linkOf(*carolEngine)) != closed.end();
    })) << "Carol's device keeps its link to Bob";
    EXPECT_TRUE(happens([&] {
        return !bobRoom.state().joinedGroupId && bobEngine->stopCount() == 1;
    })) << "Bob's device keeps its room and its open microphone";
    EXPECT_EQ(carolRoom.state().joinedGroupId, std::optional<std::string>(groupId));
    EXPECT_EQ(carolEngine->stopCount(), 0);
    try {
        const auto ids = bob.memberIds(groupId, bobAccount);
        log.stage("Bob's device reads " + std::to_string(ids.size()) + " members, itself " +
                  (ids.contains(bobAccount.id) ? "among them" : "not among them"));
    } catch (const std::exception& error) {
        log.stage(std::string("Bob's device cannot read the members: ") + error.what());
    }
    EXPECT_THROW(bobRoom.join(groupId), Error);
    EXPECT_FALSE(bobRoom.state().joinedGroupId);
}

// Kannu has no way to disband a group either.
void disband(Device& admin, const Account& account, const std::string& groupId) {
    admin.close();
    {
        test::MarmotCClient marmot(admin.configuration, admin.store);
        marmot.check(marmot_client_start(marmot.get()));
        MarmotGroupMutationResult* enabled = nullptr;
        marmot.check(marmot_enable_group_disbanding(marmot.get(), account.reference.c_str(),
                                                    groupId.c_str(), &enabled));
        marmot_group_mutation_result_free(enabled);
        MarmotDisbandRequest* request = nullptr;
        marmot.check(marmot_disband_group(marmot.get(), account.reference.c_str(),
                                          groupId.c_str(), &request));
        marmot_disband_request_free(request);
        waitUntil("the admin's device has disbanded the group", [&] {
            MarmotGroupDetails* details = nullptr;
            marmot.check(marmot_group_details(marmot.get(), account.reference.c_str(),
                                              groupId.c_str(), &details));
            const bool isOver =
                details->mls_state.lifecycle_state == MARMOT_GROUP_LIFECYCLE_STATE_DISBANDED;
            marmot_group_details_free(details);
            return isOver;
        });
    }
    admin.open();
}

TEST(RelayIntegration, aGroupAnAdminDisbandsEndsItsVoiceRoom) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";

    test::TemporaryFolder folder;
    StageLog log;
    Device alice(folder, "alice");
    Device bob(folder, "bob");
    const Account aliceAccount = alice.client->createAccount();
    const Account bobAccount = bob.client->createAccount();
    published(log, *alice.client, aliceAccount, "Alice");
    published(log, *bob.client, bobAccount, "Bob");
    const std::string groupId = groupOf(alice, aliceAccount, {{&bob, bobAccount}});

    const auto serviceOf = [](Device& device) {
        return std::shared_ptr<ChatService>(device.client.get(), [](ChatService*) {});
    };
    const auto canSend = [](Latest<Conversation>& conversation) {
        const auto newest = conversation.get();
        return newest && newest->canSend;
    };
    {
        Collected events;
        auto eventFeed = bob.client->groupEvents([&](const GroupEvent& event) { events.add(event); });
        Latest<Conversation> conversation;
        auto feed = bob.client->conversation(
            groupId, bobAccount, [&](Conversation next) { conversation.set(std::move(next)); }, {});
        waitUntil("Bob may write", [&] { return canSend(conversation); });
        const auto engine = std::make_shared<test::FakeCallEngine>();
        VoiceRoom room(bobAccount, serviceOf(bob), engine);
        room.setLog([&](const std::string& line) { log.stage("Bob's room: " + line); });
        room.join(groupId);
        ASSERT_EQ(room.state().joinedGroupId, std::optional<std::string>(groupId));

        disband(alice, aliceAccount, groupId);
        log.stage("Alice disbanded the group");
        waitUntil("Bob's device may write no more", [&] { return !canSend(conversation); });
        waitUntil("Bob's device is out of the voice room",
                  [&] { return !room.state().joinedGroupId && engine->stopCount() == 1; });
        const auto seen = events.values();
        log.stage(std::to_string(std::ranges::count(
                      seen, GroupEvent{bobAccount.id, groupId, GroupLeft{}})) +
                  " events said that the group is over");
        // Marmot keeps the list of a disbanded group, so it says nothing of the end.
        log.stage("Bob's device reads " +
                  std::to_string(bob.memberIds(groupId, bobAccount).size()) + " members");
    }

    // Marmot says it once more at the next start.
    bob.close();
    bob.open();
    Collected events;
    auto eventFeed = bob.client->groupEvents([&](const GroupEvent& event) { events.add(event); });
    Latest<Conversation> conversation;
    auto feed = bob.client->conversation(
        groupId, bobAccount, [&](Conversation next) { conversation.set(std::move(next)); }, {});
    waitUntil("Bob's device reads the group again", [&] { return conversation.get().has_value(); });
    EXPECT_FALSE(canSend(conversation));
    const auto engine = std::make_shared<test::FakeCallEngine>();
    VoiceRoom room(bobAccount, serviceOf(bob), engine);
    std::this_thread::sleep_for(std::chrono::seconds(3));
    EXPECT_FALSE(room.state().joinedGroupId);
    EXPECT_EQ(engine->stopCount(), 0);
    const auto again = events.values();
    log.stage(std::to_string(std::ranges::count(
                  again, GroupEvent{bobAccount.id, groupId, GroupLeft{}})) +
              " events said so after the next start");
}

TEST(RelayIntegration, signingOutLeavesTheGroupAndNothingOnTheDevice) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";

    test::TemporaryFolder folder;
    test::TemporaryFolder bobFolder;
    StageLog log;
    Device alice(folder, "alice");
    Device bob(bobFolder, "bob");
    const Account aliceAccount = alice.client->createAccount();
    const Account bobAccount = bob.client->createAccount();
    published(log, *alice.client, aliceAccount, "Alice");
    published(log, *bob.client, bobAccount, "Bob");
    const std::string groupId = groupOf(alice, aliceAccount, {{&bob, bobAccount}});
    EXPECT_EQ(alice.client->onlyAdminChats(aliceAccount).titles.size(), 1u);
    EXPECT_EQ(bob.client->onlyAdminChats(bobAccount), OnlyAdminChats());
    log.stage("Alice is the only admin of a group that Bob is in");

    const std::string key = bob.client->secretKey(bobAccount);
    const std::vector<std::string> texts{bobAccount.id,
                                         bobAccount.npub,
                                         bobAccount.displayName,
                                         aliceAccount.id,
                                         aliceAccount.displayName,
                                         bob.store->secretKeyHex(bobAccount.id).value(),
                                         key};
    EXPECT_EQ(bob.client->signOut(bobAccount), SignOutResult());
    EXPECT_EQ(bob.store->count(), 0u);
    bob.close();
    EXPECT_FALSE(test::filesNaming(bobFolder.path(), texts).empty());
    bob.open();
    EXPECT_EQ(test::filesNaming(bobFolder.path(), texts), std::vector<std::string>());
    EXPECT_EQ(bob.client->unreadSignOut(), SignOutResult());
    waitUntil("Alice's group is without Bob", [&] {
        return alice.memberIds(groupId, aliceAccount) == std::set<std::string>{aliceAccount.id};
    });
    log.stage("Bob signed out: his device holds nothing and the group is without him");

    signIn(*bob.client, key, log);
    ASSERT_EQ(bob.client->accounts().size(), 1u);
    EXPECT_EQ(bob.client->accounts().front().id, bobAccount.id);
    EXPECT_FALSE(bob.client->unreadSignOut());
    log.stage("the same key signed in on the same storage");

    EXPECT_EQ(alice.client->onlyAdminChats(aliceAccount), OnlyAdminChats());
    EXPECT_EQ(alice.client->signOut(aliceAccount), SignOutResult());
    log.stage("Alice signed out of a group she was alone in");
}

#ifndef _WIN32

// Passes connections on to a relay on this machine until it is stopped, as when a laptop goes
// offline.
class Forwarder {
public:
    explicit Forwarder(const std::string& relay) {
        relay_.sin_family = AF_INET;
        relay_.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        port_ = portOf(relay);
        listener_ = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
        sockaddr_in own = relay_;
        own.sin_port = 0;
        socklen_t size = sizeof own;
        if (::bind(listener_, reinterpret_cast<sockaddr*>(&own), size) != 0 ||
            ::listen(listener_, 16) != 0 ||
            ::getsockname(listener_, reinterpret_cast<sockaddr*>(&own), &size) != 0)
            throw std::runtime_error("no port to listen on");
        url_ = "ws://127.0.0.1:" + std::to_string(ntohs(own.sin_port));
        thread_ = std::thread([this] { run(); });
    }
    ~Forwarder() { stop(); }

    const std::string& url() const { return url_; }
    // Keeps the connections from now on and passes nothing on.
    void silence() { isSilent_ = true; }
    // Passes on to another relay from now on, and closes the connections there are.
    void moveTo(const std::string& relay) {
        port_ = portOf(relay);
        isMoving_ = true;
    }
    int connections() const { return connections_; }
    void stop() {
        stopping_ = true;
        if (thread_.joinable()) thread_.join();
    }

private:
    static std::uint16_t portOf(const std::string& relay) {
        return std::uint16_t(std::stoi(relay.substr(relay.rfind(':') + 1)));
    }

    void run() {
        std::vector<pollfd> open{{listener_, POLLIN, 0}};
        // The socket each one passes on to, at the same place.
        std::vector<int> others{-1};
        std::vector<char> bytes(1 << 16);
        while (!stopping_) {
            ::poll(open.data(), open.size(), 50);
            if (isMoving_.exchange(false)) {
                for (std::size_t i = 1; i < open.size(); ++i) ::close(open[i].fd);
                open.resize(1);
                others.resize(1);
                connections_ = 0;
            }
            for (std::size_t i = 1; i < open.size(); ++i) {
                if (!open[i].revents) continue;
                const ssize_t read = ::recv(open[i].fd, bytes.data(), bytes.size(), 0);
                bool isPassedOn = read > 0;
                if (isPassedOn && isSilent_) continue;
                for (ssize_t sent = 0; isPassedOn && sent < read;) {
                    const ssize_t more =
                        ::send(others[i], bytes.data() + sent, read - sent, MSG_NOSIGNAL);
                    isPassedOn = more > 0;
                    sent += more;
                }
                if (isPassedOn) continue;
                // Each pair lies side by side, from place 1 on.
                const std::size_t first = i - (i - 1) % 2;
                for (const std::size_t at : {first, first + 1}) ::close(open[at].fd);
                open.erase(open.begin() + first, open.begin() + first + 2);
                others.erase(others.begin() + first, others.begin() + first + 2);
                break;
            }
            if (open.front().revents) {
                const int client = ::accept(listener_, nullptr, nullptr);
                const int relay = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
                relay_.sin_port = htons(port_);
                ::connect(relay, reinterpret_cast<const sockaddr*>(&relay_), sizeof relay_);
                open.push_back({client, POLLIN, 0});
                open.push_back({relay, POLLIN, 0});
                others.insert(others.end(), {relay, client});
                ++connections_;
            }
        }
        for (const auto& each : open) ::close(each.fd);
    }

    sockaddr_in relay_{};
    int listener_ = -1;
    std::string url_;
    std::atomic<bool> stopping_ = false;
    std::atomic<bool> isSilent_ = false;
    std::atomic<bool> isMoving_ = false;
    std::atomic<std::uint16_t> port_ = 0;
    std::atomic<int> connections_ = 0;
    std::thread thread_;
};

// Signing out waits for a join under way, so a join has to end also with a relay that takes the
// connection and answers nothing.
TEST(RelayIntegration, aSilentRelayHoldsAJoinOnlySoLong) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";
    const std::string relay = test::testRelays().front();
    if (!relay.starts_with("ws://") || !Configuration::isOnThisDevice(relay))
        GTEST_SKIP() << "needs a relay on this machine";

    Forwarder forwarder(relay);
    test::TemporaryFolder folder;
    StageLog log;
    Device alice(folder, "alice", forwarder.url());
    Device bob(folder, "bob", forwarder.url());
    const Account aliceAccount = alice.client->createAccount();
    const Account bobAccount = bob.client->createAccount();
    published(log, *alice.client, aliceAccount, "Alice");
    published(log, *bob.client, bobAccount, "Bob");
    const std::string groupId = groupOf(alice, aliceAccount, {{&bob, bobAccount}});

    forwarder.silence();
    const CallSignal join = CallSignal::join();
    const auto start = std::chrono::steady_clock::now();
    EXPECT_EQ(bob.memberIds(groupId, bobAccount).size(), 2u);
    log.stage("Bob read the members");
    for (int i = 0; i < 2; ++i) {
        try {
            bob.client->sendGroupEvent(join.kind(), join.content("00000000000000b0"), {}, groupId,
                                       bobAccount);
            log.stage("a join was sent");
        } catch (const Error& error) {
            log.stage(std::string("a join failed: ") + error.what());
        }
    }
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::minutes(2));
}

TEST(RelayIntegration, aSignOutThatNoRelayHearsSaysThatTheGroupsAreUnsure) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";
    const std::string relay = test::testRelays().front();
    if (!relay.starts_with("ws://") || !Configuration::isOnThisDevice(relay))
        GTEST_SKIP() << "needs a relay on this machine";

    Forwarder forwarder(relay);
    test::TemporaryFolder folder;
    StageLog log;
    Device alice(folder, "alice", forwarder.url());
    Device bob(folder, "bob", forwarder.url());
    const Account aliceAccount = alice.client->createAccount();
    const Account bobAccount = bob.client->createAccount();
    published(log, *alice.client, aliceAccount, "Alice");
    published(log, *bob.client, bobAccount, "Bob");
    groupOf(alice, aliceAccount, {{&bob, bobAccount}});
    waitUntil("a relay is connected", [&] { return alice.client->isConnected(); });

    forwarder.stop();
    waitUntil("no relay is connected", [&] { return !alice.client->isConnected(); });
    SignOutResult expected;
    expected.isKeyPackageLeft = true;
    expected.areGroupsUnsure = true;
    EXPECT_EQ(bob.client->signOut(bobAccount), expected);
    log.stage("Bob signed out with no relay");
}

TEST(RelayIntegration, aMessageTheRelayRefusedIsTakenFromTheChat) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";
    const std::string relay = test::testRelays().front();
    if (!relay.starts_with("ws://") || !Configuration::isOnThisDevice(relay))
        GTEST_SKIP() << "needs a relay on this machine";
    // One that takes no group messages, which are of kind 445.
    const char* refusing = std::getenv("KANNU_TEST_REFUSING_RELAY");
    if (!refusing || !Configuration::isOnThisDevice(refusing))
        GTEST_SKIP() << "set KANNU_TEST_REFUSING_RELAY";

    Forwarder forwarder(relay);
    test::TemporaryFolder folder;
    StageLog log;
    Device alice(folder, "alice", forwarder.url());
    Device bob(folder, "bob", forwarder.url());
    const Account aliceAccount = alice.client->createAccount();
    const Account bobAccount = bob.client->createAccount();
    published(log, *alice.client, aliceAccount, "Alice");
    published(log, *bob.client, bobAccount, "Bob");
    const std::string groupId = groupOf(alice, aliceAccount, {{&bob, bobAccount}});

    Latest<Conversation> view;
    auto feed = alice.client->conversation(
        groupId, aliceAccount, [&](Conversation next) { view.set(std::move(next)); }, {});
    // The newest row that holds a text.
    const auto newest = [&]() -> std::optional<ChatMessage> {
        const auto shown = view.get();
        if (!shown) return {};
        for (auto each = shown->messages.rbegin(); each != shown->messages.rend(); ++each)
            if (textOf(each->content)) return *each;
        return {};
    };
    waitUntil("Alice may send", [&] { return view.get() && view.get()->canSend; });
    Latest<std::vector<Chat>> chats;
    auto list = alice.client->chats(
        aliceAccount, [&](std::vector<Chat> next) { chats.set(std::move(next)); },
        [&](const Error& error) { log.stage(std::string("the list ended: ") + error.what()); });

    forwarder.moveTo(refusing);
    // A text sent with no connection waits for one, and is not refused.
    waitUntil("both devices are connected again", [&] { return forwarder.connections() >= 2; });
    std::this_thread::sleep_for(std::chrono::seconds(5));
    try {
        alice.client->sendText("moi", groupId, aliceAccount);
    } catch (const Error& error) {
        log.stage(std::string("the send ended with: ") + error.what());
    }
    waitUntil("the message did not go out",
              [&] { return newest() && newest()->delivery == Delivery::failed; },
              std::chrono::seconds(20));
    log.stage("the relay refused the message");
    const std::string id = newest()->id;

    EXPECT_EQ(alice.client->draft(groupId, aliceAccount), "");
    alice.client->saveDraft("moi\nhei", groupId, aliceAccount);
    EXPECT_EQ(alice.client->draft(groupId, aliceAccount), "moi\nhei");
    const auto shows = [&](const std::optional<std::string>& draft) {
        const auto shown = chats.get();
        return shown && shown->size() == 1 && shown->front().draft == draft &&
               shown->front().preview.has_value();
    };
    waitUntil("the list shows the draft", [&] { return shows("moi\nhei"); },
              std::chrono::seconds(10));
    alice.client->saveDraft("", groupId, aliceAccount);
    waitUntil("the list shows the message again", [&] { return shows({}); },
              std::chrono::seconds(10));
    EXPECT_EQ(alice.client->draft(groupId, aliceAccount), "");

    EXPECT_TRUE(alice.client->discardFailedSend(id, groupId, aliceAccount));
    waitUntil("the message is gone", [&] { return !newest(); });
    EXPECT_FALSE(alice.client->discardFailedSend(id, groupId, aliceAccount));
    log.stage("Alice took the message from the chat");
}

#endif

TEST(RelayIntegration, aGroupKeepsTheOnlyAdminWhoSignedOut) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";

    test::TemporaryFolder folder;
    StageLog log;
    Device alice(folder, "alice");
    Device bob(folder, "bob");
    const Account aliceAccount = alice.client->createAccount();
    const Account bobAccount = bob.client->createAccount();
    published(log, *alice.client, aliceAccount, "Alice");
    published(log, *bob.client, bobAccount, "Bob");
    const std::string groupId = groupOf(alice, aliceAccount, {{&bob, bobAccount}});

    SignOutResult expected;
    expected.groupsNotLeft = 1;
    EXPECT_EQ(alice.client->signOut(aliceAccount), expected);
    EXPECT_EQ(bob.memberIds(groupId, bobAccount),
              (std::set<std::string>{aliceAccount.id, bobAccount.id}));
}

TEST(RelayIntegration, anAdminWhoSignsOutLeavesTheGroupToTheOther) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";

    test::TemporaryFolder folder;
    StageLog log;
    Device alice(folder, "alice");
    Device bob(folder, "bob");
    const Account aliceAccount = alice.client->createAccount();
    const Account bobAccount = bob.client->createAccount();
    published(log, *alice.client, aliceAccount, "Alice");
    published(log, *bob.client, bobAccount, "Bob");
    const std::string groupId = groupOf(alice, aliceAccount, {{&bob, bobAccount}});
    promote(alice, aliceAccount, groupId, bobAccount, 1);
    EXPECT_EQ(alice.client->onlyAdminChats(aliceAccount), OnlyAdminChats());
    EXPECT_EQ(bob.client->onlyAdminChats(bobAccount), OnlyAdminChats());
    log.stage("Bob is an admin beside Alice");

    EXPECT_EQ(alice.client->signOut(aliceAccount), SignOutResult());
    waitUntil("the group is without Alice", [&] {
        return bob.memberIds(groupId, bobAccount) == std::set<std::string>{bobAccount.id};
    });
}

TEST(RelayIntegration, anotherDeviceWithTheKeyKeepsTheAccountInTheGroup) {
    const char* enabled = std::getenv("KANNU_RELAY_TESTS");
    if (!enabled || std::string(enabled) != "1") GTEST_SKIP() << "set KANNU_RELAY_TESTS=1";

    test::TemporaryFolder folder;
    StageLog log;
    Device first(folder, "first");
    const Account account = first.client->createAccount();
    published(log, *first.client, account, "the first device");
    Device second(folder, "second");
    signIn(*second.client, first.client->secretKey(account), log);
    const Account sameAccount = second.client->accounts().front();
    published(log, *second.client, sameAccount, "the second device");
    Device bob(folder, "bob");
    const Account bobAccount = bob.client->createAccount();
    published(log, *bob.client, bobAccount, "Bob");
    const std::string groupId =
        groupOf(bob, bobAccount, {{&first, account}, {&second, sameAccount}});
    // Marmot C reports this case for an admin alone.
    promote(bob, bobAccount, groupId, account, 2);
    awaitAdmin(first, account, groupId);
    log.stage("both devices are in the group and the account is an admin");

    SignOutResult expected;
    expected.groupsOfOtherDevice = 1;
    EXPECT_EQ(first.client->signOut(account), expected);
    EXPECT_TRUE(second.memberIds(groupId, sameAccount).contains(account.id));
}

}  // namespace
}  // namespace kannu
