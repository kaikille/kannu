#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include "kannu/models.h"
#include "message_history.h"

namespace kannu {

// A chat that is open: Marmot's window on its newest rows, joined to the older ones. The window,
// the store's changes and what the person asks for come on threads of their own, and onUpdate gets
// what each leads to one at a time and in order.
class OpenChat {
public:
    OpenChat(std::string groupId, std::string accountId, MessageHistory::Read read,
             std::function<void(Conversation)> onUpdate)
        : groupId_(std::move(groupId)),
          accountId_(std::move(accountId)),
          read_(std::move(read)),
          onUpdate_(std::move(onUpdate)) {}

    bool shows(const std::string& groupId, const std::string& accountId) const {
        return groupId_ == groupId && accountId_ == accountId;
    }

    // The window as Marmot gives it now, its rows apart from the rest.
    void windowMoved(Conversation window, MessageHistory::Rows rows, bool hasOlder) {
        std::lock_guard lock(mutex_);
        if (!onUpdate_) return;
        window_ = std::move(window);
        history_.windowMoved(std::move(rows), hasOlder, read_);
        show();
    }

    // Hands the history's rows and their reader to change, which answers whether the older ones
    // are others now.
    void follow(const std::function<bool(MessageHistory&, const MessageHistory::Read&)>& change) {
        std::lock_guard lock(mutex_);
        if (onUpdate_ && change(history_, read_)) show();
    }

    // As MessageHistory's.
    std::optional<int> loadOlder() {
        std::lock_guard lock(mutex_);
        if (!onUpdate_) return std::nullopt;
        const auto found = history_.loadOlder(read_);
        if (found) show();
        return found;
    }

    // Waits for an onUpdate that runs. None runs after it.
    void close() {
        std::lock_guard lock(mutex_);
        onUpdate_ = nullptr;
    }

private:
    void show() {
        if (!window_) return;
        Conversation shown = *window_;
        for (auto& row : history_.all())
            if (row.message) shown.messages.push_back(std::move(*row.message));
        shown.hasOlder = history_.hasOlder();
        shown.failure = history_.failure();
        onUpdate_(std::move(shown));
    }

    const std::string groupId_;
    const std::string accountId_;
    const MessageHistory::Read read_;
    std::mutex mutex_;
    std::function<void(Conversation)> onUpdate_;
    // Without its messages.
    std::optional<Conversation> window_;
    MessageHistory history_;
};

}  // namespace kannu
