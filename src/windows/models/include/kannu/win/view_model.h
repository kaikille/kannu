#pragma once

#include <chrono>
#include <cstddef>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "kannu/chat_writing.h"
#include "kannu/models.h"

namespace kannu::win {

// Where a model's work runs. Every ChatService call blocks until Marmot answers, so it runs off
// the app's thread, and what it brings back is handed to the models on the app's thread. The
// dispatcher outlives every model made with it and every job given to it.
class Dispatcher {
public:
    virtual ~Dispatcher() = default;
    // Runs work off the app's thread.
    virtual void background(std::function<void()> work) = 0;
    // Runs work on the app's thread. Callable from any thread.
    virtual void post(std::function<void()> work) = 0;
    // Runs work on the app's thread once delay has passed. Called on the app's thread.
    virtual void after(std::chrono::milliseconds delay, std::function<void()> work) = 0;
};

// For what outlives the models, on the same threads as theirs.
inline ChatRunner chatRunner(Dispatcher& dispatcher) {
    return {[&dispatcher](std::function<void()> work, std::function<void()> done) {
                dispatcher.background(
                    [&dispatcher, work = std::move(work), done = std::move(done)] {
                        work();
                        dispatcher.post(done);
                    });
            },
            [&dispatcher](std::chrono::milliseconds delay, std::function<void()> work) {
                dispatcher.after(delay, std::move(work));
            }};
}

// Calls each function connected to it, on the app's thread.
template <typename... Args>
class Signal {
public:
    using Connection = std::size_t;

    Connection connect(std::function<void(Args...)> slot) {
        slots_.emplace_back(++last_, std::move(slot));
        return last_;
    }
    void disconnect(Connection connection) {
        std::erase_if(slots_, [&](const auto& slot) { return slot.first == connection; });
    }
    void operator()(Args... args) const {
        const auto slots = slots_;
        for (const auto& slot : slots) slot.second(args...);
    }

private:
    std::vector<std::pair<Connection, std::function<void(Args...)>>> slots_;
    Connection last_ = 0;
};

// What every screen's model shares: the last error, for the view to show and clear, and the
// way its work leaves the app's thread and comes back.
class ViewModel {
public:
    explicit ViewModel(Dispatcher& dispatcher) : dispatcher_(dispatcher) {}
    virtual ~ViewModel() = default;
    ViewModel(const ViewModel&) = delete;
    ViewModel& operator=(const ViewModel&) = delete;

    const std::optional<Error::Code>& error() const { return error_; }
    // Marmot's own words for an error the app has no wording for, empty otherwise.
    const std::string& errorDetail() const { return errorDetail_; }
    virtual void clearError();

    // Something the model shows changed.
    Signal<> changed;

protected:
    // Hands a function to the app's thread from any thread. It runs only if the model is still
    // there, which is checked on the app's thread, where models are made and destroyed.
    class Poster {
    public:
        void operator()(std::function<void()> body) const {
            dispatcher_->post([alive = alive_, body = std::move(body)] {
                if (!alive.expired()) body();
            });
        }

    private:
        friend class ViewModel;
        Poster(Dispatcher* dispatcher, std::weak_ptr<char> alive)
            : dispatcher_(dispatcher), alive_(std::move(alive)) {}
        Dispatcher* dispatcher_;
        std::weak_ptr<char> alive_;
    };

    Poster poster() const { return Poster(&dispatcher_, alive_); }
    Dispatcher& dispatcher() const { return dispatcher_; }
    void after(std::chrono::milliseconds delay, std::function<void()> body);

    // Runs work off the app's thread; its result or its error comes back on the app's thread,
    // unless the model is gone by then.
    template <typename Work, typename Done>
    void inBackground(Work work, Done done, std::function<void(const Error&)> failed) {
        dispatcher_.background([post = poster(), work = std::move(work), done = std::move(done),
                                failed = std::move(failed)]() mutable {
            using Result = std::invoke_result_t<Work&>;
            std::function<void()> deliver;
            try {
                if constexpr (std::is_void_v<Result>) {
                    work();
                    deliver = [done]() mutable { done(); };
                } else {
                    auto result = std::make_shared<Result>(work());
                    deliver = [done, result]() mutable { done(std::move(*result)); };
                }
            } catch (const Error& error) {
                deliver = [failed, error] { failed(error); };
            } catch (const std::exception& error) {
                deliver = [failed, error = Error(Error::Code::other, error.what())] {
                    failed(error);
                };
            }
            post(std::move(deliver));
        });
    }

    void fail(const Error& error);

private:
    Dispatcher& dispatcher_;
    std::shared_ptr<char> alive_ = std::make_shared<char>();
    std::optional<Error::Code> error_;
    std::string errorDetail_;
};

// Text a person typed, without the white space around it.
std::string trimmed(const std::string& text);

}  // namespace kannu::win
