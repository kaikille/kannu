#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "kannu/chat_service.h"
#include "kannu/win/rows.h"
#include "kannu/win/view_model.h"

namespace kannu::win {

enum class MemberProblem { none, notAKey, isYourself, alreadyListed };

// A named account that could not be added to a group.
struct NotAdded {
    std::string memberId;
    std::string npub;
    MemberOutcome::Status status;

    bool operator==(const NotAdded&) const = default;
};

// The list of people being added to a group, typed or pasted as npubs.
class MemberEntry final : public ViewModel {
public:
    MemberEntry(Dispatcher& dispatcher, Account account, std::shared_ptr<ChatService> service);

    const std::string& reference() const { return reference_; }
    void setReference(const std::string& reference);
    const MemberRows& members() const { return members_; }
    MemberRows& members() { return members_; }
    MemberProblem problem() const { return problem_; }
    bool hasPendingReference() const { return !trimmed(reference_).empty(); }

    // Moves the typed reference into the list, then tells whether it could: false when the
    // reference is not a key that can be added.
    void add(std::function<void(bool)> done = [](bool) {});
    void remove(const std::string& memberId);

private:
    void setProblem(MemberProblem problem);

    Account account_;
    std::shared_ptr<ChatService> service_;
    std::string reference_;
    MemberRows members_;
    MemberProblem problem_ = MemberProblem::none;
};

class NewGroupModel final : public ViewModel {
public:
    NewGroupModel(Dispatcher& dispatcher, Account account, std::shared_ptr<ChatService> service);

    const std::string& name() const { return name_; }
    void setName(const std::string& name);
    MemberEntry& entry() { return entry_; }
    bool isCreating() const { return isCreating_; }
    bool canCreate() const { return !isCreating_ && !trimmed(name_).empty(); }
    // Set once the group exists.
    const std::string& createdGroupId() const { return createdGroupId_; }
    const std::vector<NotAdded>& notAdded() const { return notAdded_; }
    // The group exists and everyone named was added: nothing is left to read on the screen.
    bool isDone() const { return !createdGroupId_.empty() && notAdded_.empty(); }

    void create();

private:
    Account account_;
    std::shared_ptr<ChatService> service_;
    MemberEntry entry_;
    std::string name_;
    bool isCreating_ = false;
    std::string createdGroupId_;
    std::vector<NotAdded> notAdded_;
};

class InviteModel final : public ViewModel {
public:
    InviteModel(Dispatcher& dispatcher, Account account, std::string groupId,
                std::shared_ptr<ChatService> service);

    MemberEntry& entry() { return entry_; }
    bool isInviting() const { return isInviting_; }
    bool canInvite() const;
    const std::vector<NotAdded>& notAdded() const { return notAdded_; }
    // Everyone named was invited.
    bool isDone() const { return isDone_; }

    void invite();

private:
    Account account_;
    std::string groupId_;
    std::shared_ptr<ChatService> service_;
    MemberEntry entry_;
    bool isInviting_ = false;
    bool isDone_ = false;
    std::vector<NotAdded> notAdded_;
};

}  // namespace kannu::win
