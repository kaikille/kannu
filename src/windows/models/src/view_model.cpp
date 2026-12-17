#include "kannu/win/view_model.h"

namespace kannu::win {

void ViewModel::clearError() {
    if (!error_) return;
    error_.reset();
    errorDetail_.clear();
    changed();
}

void ViewModel::fail(const Error& error) {
    error_ = error.code();
    errorDetail_ = error.code() == Error::Code::other ? error.what() : "";
    changed();
}

void ViewModel::after(std::chrono::milliseconds delay, std::function<void()> body) {
    dispatcher_.after(delay, [alive = std::weak_ptr<char>(alive_), body = std::move(body)] {
        if (!alive.expired()) body();
    });
}

std::string trimmed(const std::string& text) {
    constexpr const char* space = " \t\n\r\f\v";
    const auto first = text.find_first_not_of(space);
    if (first == std::string::npos) return {};
    return text.substr(first, text.find_last_not_of(space) - first + 1);
}

}  // namespace kannu::win
