#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "kannu/models.h"

namespace kannu {

class ChatService;

// How a platform leaves the app's thread and comes back to it.
struct ChatRunner {
    // Runs work off the app's thread, and done on it afterwards.
    std::function<void(std::function<void()> work, std::function<void()> done)> run;
    // Runs work on the app's thread once delay has passed.
    std::function<void(std::chrono::milliseconds delay, std::function<void()> work)> after;
};

// What is written in one chat, what of it is on its way out, and what went wrong there. It outlives
// the chat's view model, since a chat can be left and opened again before a send has ended. Every
// member is called on the app's thread.
class ChatWriting : public std::enable_shared_from_this<ChatWriting> {
public:
    static constexpr std::chrono::milliseconds pause{500};

    ChatWriting(std::weak_ptr<ChatService> service, Account account, std::string groupId,
                ChatRunner runner);

    // What the message field holds.
    const std::string& text() const { return text_; }
    // Stores what is written once nothing was typed for a pause.
    void setText(std::string text);

    // What the person has still to be told, the oldest first. Null when there is nothing.
    const Error* error() const { return errors_.empty() ? nullptr : &errors_.front(); }
    void tell(const Error& error);
    void closeError();

    // Reads the stored draft, the first time it is called.
    void load() { load({}); }
    // Stores what is written, as the chat is left.
    void leave();
    // Stores what is written, as the app closes, and calls done once that and every text on its
    // way have ended, well or not. False when there is nothing to wait for: done is not called.
    bool finish(std::function<void()> done);

    // Sends a text in place of all that is in the message field.
    void send(std::string text);
    // Whether a message of this chat did not go out and its text can be sent once more.
    bool canSendAgain(const ChatMessage& message) const;
    // Sends the text of such a message as a new one, in place of the old one where Marmot lets
    // that go.
    void sendAgain(const ChatMessage& message);
    bool canDiscard(const ChatMessage& message) const;
    // Takes a message that did not go out from the chat, on this device alone.
    void discard(const ChatMessage& message);

    // Calls changed after each change of the above, for as long as what it returns lives.
    [[nodiscard]] std::shared_ptr<void> listen(std::function<void()> changed);

private:
    friend class ChatWritings;
    using Then = std::function<void(const std::optional<Error>& failure)>;
    struct Sending {
        std::size_t id;
        std::string text;
        bool hasFailed = false;
    };

    void call(std::function<void(ChatService&)> work, Then then);
    void load(Then then);
    void store(Then then);
    void storeNext();
    std::string kept() const;
    void putBack(const std::string& text);
    std::size_t begin(const std::string& text);
    void deliver(std::size_t sending, const std::string& text, std::function<void()> then);
    void end(std::size_t sending, const std::optional<Error>& failure, bool isTextLoose);
    void changed();

    std::weak_ptr<ChatService> service_;
    Account account_;
    std::string groupId_;
    ChatRunner runner_;
    std::string text_;
    std::vector<Error> errors_;
    // The texts on their way that no row holds for certain, the oldest first. One that did not go
    // out waits here for the ones after it, so they come back in the order they were written.
    std::vector<Sending> underWay_;
    std::size_t lastSending_ = 0;
    // The messages whose text is on its way again, and the lost ones it was sent for already.
    std::set<std::string> sendingAgain_;
    std::set<std::string> sentAgain_;
    bool isLoaded_ = false;
    // The draft as Marmot has it, as far as this device knows.
    std::string stored_;
    std::vector<Then> waitingForLoad_;
    bool isStoring_ = false;
    std::vector<Then> waitingForStore_;
    std::size_t typed_ = 0;
    // How many calls to Marmot have not ended.
    std::size_t running_ = 0;
    std::vector<std::function<void()>> waitingForEnd_;
    std::vector<std::weak_ptr<std::function<void()>>> listeners_;
};

// What is written in every chat opened since the storage was.
class ChatWritings {
public:
    // Call as a chat is opened. From then on a lost message can be sent again once more.
    std::shared_ptr<ChatWriting> open(const std::shared_ptr<ChatService>& service,
                                      const Account& account, const std::string& groupId,
                                      const ChatRunner& runner);
    // Every chat's finish. done is called once all of them have ended.
    bool finish(std::function<void()> done);

private:
    std::map<std::pair<std::string, std::string>, std::shared_ptr<ChatWriting>> writings_;
};

}  // namespace kannu
