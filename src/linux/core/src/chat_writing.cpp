#include "kannu/chat_writing.h"

#include <algorithm>
#include <exception>
#include <utility>

#include "kannu/chat_service.h"

namespace kannu {

namespace {

std::string joined(const std::string& text, const std::string& rest) {
    return rest.empty() ? text : text + "\n" + rest;
}

}  // namespace

ChatWriting::ChatWriting(std::weak_ptr<ChatService> service, Account account, std::string groupId,
                         ChatRunner runner)
    : service_(std::move(service)),
      account_(std::move(account)),
      groupId_(std::move(groupId)),
      runner_(std::move(runner)) {}

void ChatWriting::setText(std::string text) {
    if (text == text_) return;
    text_ = std::move(text);
    runner_.after(pause, [weak = weak_from_this(), typed = ++typed_] {
        if (const auto self = weak.lock(); self && self->typed_ == typed) self->store({});
    });
    changed();
}

void ChatWriting::tell(const Error& error) {
    // The app shows Marmot's own words only for an error it has no wording for.
    const bool isKnown = std::ranges::any_of(errors_, [&](const Error& each) {
        return each.code() == error.code() && (error.code() != Error::Code::other ||
                                               std::string(each.what()) == error.what());
    });
    if (isKnown) return;
    errors_.push_back(error);
    changed();
}

void ChatWriting::closeError() {
    if (errors_.empty()) return;
    errors_.erase(errors_.begin());
    changed();
}

void ChatWriting::leave() {
    load([this](const std::optional<Error>&) { store({}); });
}

bool ChatWriting::finish(std::function<void()> done) {
    const bool isStored = !isStoring_ && kept() == stored_;
    if (isStored && underWay_.empty() && sendingAgain_.empty()) return false;
    if (!isStored) leave();
    if (running_ == 0) return false;
    waitingForEnd_.push_back(std::move(done));
    return true;
}

void ChatWriting::send(std::string text) {
    const auto sending = begin(text);
    setText({});
    deliver(sending, text, {});
}

bool ChatWriting::canSendAgain(const ChatMessage& message) const {
    return std::holds_alternative<std::string>(message.content) &&
           (message.delivery == Delivery::failed || message.delivery == Delivery::lost) &&
           !sendingAgain_.contains(message.id) && !sentAgain_.contains(message.id);
}

void ChatWriting::sendAgain(const ChatMessage& message) {
    if (!canSendAgain(message)) return;
    const std::string id = message.id;
    const std::string text = std::get<std::string>(message.content);
    sendingAgain_.insert(id);
    changed();
    // Marmot gives a text sent twice in one second the same id, so the new row may have it.
    const auto done = [this, id] { sendingAgain_.erase(id); };
    if (message.delivery == Delivery::lost) {
        return call(
            [text, group = groupId_, account = account_](ChatService& service) {
                service.sendText(text, group, account);
            },
            [this, id, done](const std::optional<Error>& failure) {
                done();
                if (failure) return tell(*failure);
                sentAgain_.insert(id);
                changed();
            });
    }
    const auto sending = begin(text);
    const auto stop = [this, sending, done](const std::optional<Error>& failure, bool isTextLoose) {
        done();
        end(sending, failure, isTextLoose);
    };
    const auto discardAndSend = [this, id, text, sending, done, stop] {
        auto isDiscarded = std::make_shared<bool>(false);
        call(
            [id, isDiscarded, group = groupId_, account = account_](ChatService& service) {
                *isDiscarded = service.discardFailedSend(id, group, account);
            },
            [this, text, sending, done, stop, isDiscarded](const std::optional<Error>& failure) {
                // Marmot can answer too late and discard it all the same.
                if (failure) return stop(failure, failure->code() != Error::Code::notReady);
                if (!*isDiscarded) return stop({}, false);
                deliver(sending, text, done);
            });
    };
    // The row holds the only copy of the text, so the stored draft holds it meanwhile.
    load([this, stop, discardAndSend](const std::optional<Error>& unread) {
        if (unread) return stop(unread, false);
        store([stop, discardAndSend](const std::optional<Error>& unstored) {
            if (unstored) return stop(unstored, false);
            discardAndSend();
        });
    });
}

bool ChatWriting::canDiscard(const ChatMessage& message) const {
    return message.delivery == Delivery::failed && !sendingAgain_.contains(message.id);
}

void ChatWriting::discard(const ChatMessage& message) {
    if (!canDiscard(message)) return;
    call(
        [id = message.id, group = groupId_, account = account_](ChatService& service) {
            service.discardFailedSend(id, group, account);
        },
        [this](const std::optional<Error>& failure) {
            if (failure) tell(*failure);
        });
}

std::shared_ptr<void> ChatWriting::listen(std::function<void()> changed) {
    auto listener = std::make_shared<std::function<void()>>(std::move(changed));
    listeners_.push_back(listener);
    return listener;
}

void ChatWriting::call(std::function<void(ChatService&)> work, Then then) {
    const auto service = service_.lock();
    if (!service) return;
    auto failure = std::make_shared<std::optional<Error>>();
    ++running_;
    runner_.run(
        [service, failure, work = std::move(work)] {
            try {
                work(*service);
            } catch (const Error& error) {
                failure->emplace(error);
            } catch (const std::exception& error) {
                failure->emplace(Error::Code::other, error.what());
            }
        },
        [self = shared_from_this(), failure, then = std::move(then)] {
            // It may make the next call.
            if (then) then(*failure);
            if (--self->running_ > 0) return;
            for (const auto& each : std::exchange(self->waitingForEnd_, {})) each();
        });
}

void ChatWriting::load(Then then) {
    if (isLoaded_) {
        if (then) then({});
        return;
    }
    waitingForLoad_.push_back(std::move(then));
    if (waitingForLoad_.size() > 1) return;
    auto stored = std::make_shared<std::string>();
    call([stored, group = groupId_,
          account = account_](ChatService& service) { *stored = service.draft(group, account); },
         [this, stored](const std::optional<Error>& failure) {
             if (!failure) {
                 isLoaded_ = true;
                 stored_ = *stored;
                 if (!stored->empty()) putBack(*stored);
                 // What was typed until now could not be stored.
                 if (kept() != *stored) store({});
                 changed();
             }
             for (const auto& each : std::exchange(waitingForLoad_, {}))
                 if (each) each(failure);
         });
}

void ChatWriting::store(Then then) {
    if (!isLoaded_) {
        if (then) then({});
        return;
    }
    waitingForStore_.push_back(std::move(then));
    if (!isStoring_) storeNext();
}

// One after the other, so that an older text never takes the place of a newer one.
void ChatWriting::storeNext() {
    isStoring_ = true;
    const std::string text = kept();
    call([text, group = groupId_,
          account = account_](ChatService& service) { service.saveDraft(text, group, account); },
         [this, text,
          waiting = std::exchange(waitingForStore_, {})](const std::optional<Error>& failure) {
             isStoring_ = false;
             if (!failure) stored_ = text;
             if (!waitingForStore_.empty()) storeNext();
             for (const auto& each : waiting)
                 if (each) each(failure);
         });
}

// What the stored draft is to hold. A text on its way may come back, so it is in there too.
std::string ChatWriting::kept() const {
    std::string text = text_;
    for (auto each = underWay_.rbegin(); each != underWay_.rend(); ++each)
        text = joined(each->text, text);
    return text;
}

void ChatWriting::putBack(const std::string& text) { text_ = joined(text, text_); }

std::size_t ChatWriting::begin(const std::string& text) {
    underWay_.push_back({++lastSending_, text});
    return lastSending_;
}

void ChatWriting::deliver(std::size_t sending, const std::string& text,
                          std::function<void()> then) {
    call(
        [text, group = groupId_, account = account_](ChatService& service) {
            service.sendText(text, group, account);
        },
        [this, sending, then = std::move(then)](const std::optional<Error>& failure) {
            if (then) then();
            end(sending, failure, true);
        });
}

// isTextLoose: whether no row holds the text of a send that failed.
void ChatWriting::end(std::size_t sending, const std::optional<Error>& failure, bool isTextLoose) {
    const auto ended = std::ranges::find(underWay_, sending, &Sending::id);
    if (failure && isTextLoose)
        ended->hasFailed = true;
    else
        underWay_.erase(ended);
    while (!underWay_.empty() && underWay_.back().hasFailed) {
        putBack(underWay_.back().text);
        underWay_.pop_back();
    }
    store({});
    if (failure) tell(*failure);
    changed();
}

void ChatWriting::changed() {
    std::erase_if(listeners_, [](const auto& each) { return each.expired(); });
    for (const auto& each : std::vector(listeners_))
        if (const auto listener = each.lock()) (*listener)();
}

std::shared_ptr<ChatWriting> ChatWritings::open(const std::shared_ptr<ChatService>& service,
                                                const Account& account, const std::string& groupId,
                                                const ChatRunner& runner) {
    auto& writing = writings_[{account.id, groupId}];
    if (!writing) writing = std::make_shared<ChatWriting>(service, account, groupId, runner);
    writing->sentAgain_.clear();
    return writing;
}

bool ChatWritings::finish(std::function<void()> done) {
    const auto left = std::make_shared<std::size_t>(0);
    for (const auto& [chat, writing] : writings_)
        if (writing->finish([left, done] {
                if (--*left == 0) done();
            }))
            ++*left;
    return *left > 0;
}

}  // namespace kannu
