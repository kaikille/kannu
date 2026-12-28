#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "kannu/win/map_pictures.h"

namespace kannu::win::test {

// A server of made-up map pictures in memory, with what fetches from it and what decodes them. A
// picture is the name of its one colour.
class MemoryPictureServer {
public:
    using Answers = std::function<PictureAnswer(const PictureRequest& request)>;

    static PictureAnswer picture(const std::string& color) {
        PictureAnswer answer;
        answer.status = 200;
        answer.isWhole = true;
        answer.bytes = color;
        return answer;
    }
    static PictureAnswer status(int status) {
        PictureAnswer answer;
        answer.status = status;
        answer.isWhole = true;
        return answer;
    }

    void answer(PictureAnswer answer) {
        answerEach([answer = std::move(answer)](const auto&) { return answer; });
    }
    void answerEach(Answers answers) {
        std::lock_guard lock(state_->mutex);
        state_->answers = std::move(answers);
    }
    // Leaves every request without an answer until release.
    void hold() {
        std::lock_guard lock(state_->mutex);
        state_->isHeld = true;
    }
    void release() {
        std::vector<Held> held;
        Answers answers;
        {
            std::lock_guard lock(state_->mutex);
            state_->isHeld = false;
            answers = state_->answers;
            for (auto& [number, each] : state_->held) held.push_back(std::move(each));
            state_->held.clear();
        }
        for (const auto& each : held) each.onAnswer(answers(each.request));
    }

    // Everything that was asked, in order.
    std::vector<PictureRequest> requests() const {
        std::lock_guard lock(state_->mutex);
        return state_->requests;
    }
    std::vector<std::string> addresses() const {
        std::vector<std::string> addresses;
        for (const auto& request : requests()) addresses.push_back(request.address);
        return addresses;
    }
    // Requests that wait for an answer.
    std::size_t open() const {
        std::lock_guard lock(state_->mutex);
        return state_->held.size();
    }

    PictureFetcher fetcher() const {
        return [state = state_](PictureRequest request, auto onAnswer) -> std::shared_ptr<void> {
            Answers answers;
            std::uint64_t number = 0;
            {
                std::lock_guard lock(state->mutex);
                state->requests.push_back(request);
                number = state->requests.size();
                if (state->isHeld)
                    state->held[number] = {request, std::move(onAnswer)};
                else
                    answers = state->answers;
            }
            if (answers) onAnswer(answers(request));
            // Its last owner ends the request.
            return {nullptr, [state, number](void*) {
                        std::lock_guard lock(state->mutex);
                        state->held.erase(number);
                    }};
        };
    }
    // Null for a word that is no colour.
    static PictureDecoder decoder() {
        return [](const std::string& bytes) -> std::shared_ptr<const MapImage> {
            static const std::map<std::string, std::vector<std::uint8_t>> colors{
                {"red", {0, 0, 255, 255}}, {"green", {0, 255, 0, 255}}, {"blue", {255, 0, 0, 255}}};
            const auto found = colors.find(bytes);
            if (found == colors.end()) return nullptr;
            return std::make_shared<MapImage>(MapImage{1, 1, found->second});
        };
    }

private:
    struct Held {
        PictureRequest request;
        std::function<void(PictureAnswer)> onAnswer;
    };
    struct State {
        std::mutex mutex;
        Answers answers = [](const auto&) { return picture("red"); };
        bool isHeld = false;
        std::map<std::uint64_t, Held> held;
        std::vector<PictureRequest> requests;
    };

    const std::shared_ptr<State> state_ = std::make_shared<State>();
};

// A folder of a test's own, empty at first and gone with it.
class TestFolder {
public:
    explicit TestFolder(const std::string& name)
        : path_(std::filesystem::temp_directory_path() /
                (name + "-" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))) {
        std::filesystem::create_directories(path_);
    }
    ~TestFolder() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }
    TestFolder(const TestFolder&) = delete;
    TestFolder& operator=(const TestFolder&) = delete;

    std::filesystem::path operator/(const char* name) const { return path_ / name; }

private:
    const std::filesystem::path path_;
};

}  // namespace kannu::win::test
