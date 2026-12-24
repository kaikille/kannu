#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include <marmot.h>

#include "kannu/models.h"
#include "message_history.h"

// Marmot C's records turned into Kannu's models. Nothing here calls into Marmot C's runtime.
namespace kannu::mapping {

std::string text(const char* value);
std::optional<std::string> optionalText(const char* value);

ChatTitle title(const MarmotPresentationText& text);
AccountSetupState setupState(MarmotAccountSetupReadiness readiness);

// How the account stands in a group.
struct GroupPlace {
    bool hasOthers = false;
    // Among others. Another device of the account goes on as the admin, but it may be one the
    // person has lost.
    bool isOnlyAdmin = false;
    bool hasOtherDevice = false;
};
GroupPlace place(const MarmotGroupDetails& details);
// places are those before the sign-out, by group id. A group nobody else is in is no failure, and
// one that has no place here, since it could not be read, counts as not left. Marmot names no
// group when it could not read them.
SignOutResult signOut(const MarmotWipeOutcome& outcome,
                      const std::map<std::string, GroupPlace>& places);
MemberOutcome outcome(const MarmotMemberResolutionOutcome& outcome);

SignInProgress signIn(const MarmotOnboardingSnapshot& snapshot);
SignInProgress::Step step(const MarmotOnboardingStepState& state);
SignInProgress::StepKind stepKind(MarmotOnboardingStep step);
MarmotOnboardingStep marmotStep(SignInProgress::StepKind kind);
// Empty for a finding that reports no problem.
std::optional<SignInProgress::Problem> problem(MarmotOnboardingIssue issue);

std::vector<Chat> chats(const MarmotChatListWindowSnapshot& snapshot, const std::string& ownId);
Chat chat(const MarmotPresentedChatRow& presented, const std::string& ownId);
// Without the messages, which rows() has.
Conversation conversation(const MarmotConversationWindowSnapshot& snapshot);
MessageHistory::Rows rows(const MarmotConversationWindowSnapshot& snapshot);
MessageHistory::Row row(const MarmotTimelineMessageRecord& record,
                        const std::map<std::string, std::string>& names);
// Empty for a row the chat view does not draw: an app-defined event such as a voice room's join.
std::optional<ChatMessage> message(const MarmotTimelineMessageRecord& record,
                                   const std::map<std::string, std::string>& names);
Delivery delivery(const MarmotTimelineMessageRecord& record);
std::optional<MessageContent> content(std::uint64_t kind, const char* plaintext, bool deleted,
                                      const MarmotGroupSystemEvent* system);
SystemEvent systemEvent(const MarmotGroupSystemEvent& event);

std::optional<GroupEvent> groupEvent(const MarmotEvent& event);
// The group's record is read after its roster: an invitation that comes in between is not to pass
// for membership.
GroupRoster roster(const MarmotGroupRoster& roster, const MarmotAppGroupRecord& group);
// Without the invalidated ones, of which Marmot keeps the row.
std::vector<StoredGroupEvent> storedGroupEvents(const MarmotAppMessageRecordList& records);
// What the debug log keeps of an event: the group's state and Marmot's own faults, never a
// message.
std::optional<std::string> logLine(const MarmotEvent& event);

Error error(MarmotStatus status, const std::string& detail);

}  // namespace kannu::mapping
