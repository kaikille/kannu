#include "kannu/win/group_models.h"

#include <algorithm>

namespace kannu::win {
namespace {

std::vector<NotAdded> notAddedOf(const std::vector<MemberOutcome>& outcomes,
                                 const std::vector<Member>& members) {
    std::vector<NotAdded> result;
    for (const auto& outcome : outcomes) {
        if (outcome.status == MemberOutcome::Status::added) continue;
        auto named = std::find_if(members.begin(), members.end(),
                                  [&](const Member& member) { return member.id == outcome.id; });
        result.push_back({outcome.id, named != members.end() ? named->npub : outcome.id,
                          outcome.status});
    }
    return result;
}

}  // namespace

MemberEntry::MemberEntry(Dispatcher& dispatcher, Account account,
                         std::shared_ptr<ChatService> service)
    : ViewModel(dispatcher), account_(std::move(account)), service_(std::move(service)) {}

void MemberEntry::setReference(const std::string& reference) {
    if (reference_ == reference) return;
    reference_ = reference;
    changed();
}

void MemberEntry::add(std::function<void(bool)> done) {
    if (!hasPendingReference()) {
        done(true);
        return;
    }
    inBackground(
        [service = service_, reference = reference_] { return service->resolveMember(reference); },
        [this, done](Member member) {
            if (member.id == account_.id) {
                setProblem(MemberProblem::isYourself);
                done(false);
                return;
            }
            const auto& listed = members_.rows();
            if (std::find(listed.begin(), listed.end(), member) != listed.end()) {
                setProblem(MemberProblem::alreadyListed);
                done(false);
                return;
            }
            auto next = listed;
            next.push_back(member);
            members_.replace(std::move(next));
            reference_.clear();
            problem_ = MemberProblem::none;
            changed();
            done(true);
        },
        [this, done](const Error&) {
            setProblem(MemberProblem::notAKey);
            done(false);
        });
}

void MemberEntry::remove(const std::string& memberId) {
    auto next = members_.rows();
    std::erase_if(next, [&](const Member& member) { return member.id == memberId; });
    members_.replace(std::move(next));
    changed();
}

void MemberEntry::setProblem(MemberProblem problem) {
    if (problem_ == problem) return;
    problem_ = problem;
    changed();
}

NewGroupModel::NewGroupModel(Dispatcher& dispatcher, Account account,
                             std::shared_ptr<ChatService> service)
    : ViewModel(dispatcher),
      account_(account),
      service_(service),
      entry_(dispatcher, account, service) {}

void NewGroupModel::setName(const std::string& name) {
    if (name_ == name) return;
    name_ = name;
    changed();
}

void NewGroupModel::create() {
    if (!canCreate()) return;
    isCreating_ = true;
    changed();
    entry_.add([this](bool added) {
        if (!added) {
            isCreating_ = false;
            changed();
            return;
        }
        inBackground(
            [service = service_, account = account_, name = trimmed(name_),
             members = entry_.members().rows()] {
                return service->createGroup(name, members, account);
            },
            [this](GroupCreation creation) {
                isCreating_ = false;
                notAdded_ = notAddedOf(creation.outcomes, entry_.members().rows());
                createdGroupId_ = creation.groupId.value_or("");
                changed();
            },
            [this](const Error& error) {
                isCreating_ = false;
                changed();
                fail(error);
            });
    });
}

InviteModel::InviteModel(Dispatcher& dispatcher, Account account, std::string groupId,
                         std::shared_ptr<ChatService> service)
    : ViewModel(dispatcher),
      account_(account),
      groupId_(std::move(groupId)),
      service_(service),
      entry_(dispatcher, account, service) {
    entry_.changed.connect([this] { changed(); });
}

bool InviteModel::canInvite() const {
    return !isInviting_ && (!entry_.members().rows().empty() || entry_.hasPendingReference());
}

void InviteModel::invite() {
    if (!canInvite()) return;
    isInviting_ = true;
    changed();
    entry_.add([this](bool added) {
        if (!added || entry_.members().rows().empty()) {
            isInviting_ = false;
            changed();
            return;
        }
        inBackground(
            [service = service_, account = account_, id = groupId_,
             members = entry_.members().rows()] {
                return service->invite(members, id, account);
            },
            [this](std::vector<MemberOutcome> outcomes) {
                isInviting_ = false;
                notAdded_ = notAddedOf(outcomes, entry_.members().rows());
                isDone_ = notAdded_.empty();
                changed();
            },
            [this](const Error& error) {
                isInviting_ = false;
                changed();
                fail(error);
            });
    });
}

}  // namespace kannu::win
