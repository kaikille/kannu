#pragma once

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "kannu/screen_source.h"

namespace kannu::test {

// Bands of small dark and light blocks, about as hard to encode as text, and a dark square that
// moves with every step, as GeneratedScreenSource.swift draws them on the Mac.
inline std::vector<std::uint8_t> generatedPicture(int step, int width, int height) {
    std::vector<std::uint8_t> pixels(std::size_t(width) * std::size_t(height) * 4);
    auto set = [&](int row, int column, std::uint8_t value) {
        std::uint8_t* pixel = pixels.data() + (std::size_t(row) * width + column) * 4;
        pixel[0] = pixel[1] = pixel[2] = value;
        pixel[3] = 255;
    };
    std::uint32_t random = 12345;
    for (int row = 0; row < height; ++row) {
        for (int column = 0; column < width; ++column) {
            std::uint8_t value = 235;
            if (row / 20 % 2 == 0) {
                if (row % 3 == 0 && column % 3 == 0) random = random * 1664525u + 1013904223u;
                if ((random >> 24 & 1) == 1) value = 30;
            }
            set(row, column, value);
        }
    }
    const int left = step * 8 % (width - 16);
    for (int row = 0; row < 16; ++row)
        for (int column = left; column < left + 16; ++column) set(row, column, 16);
    return pixels;
}

// A screen source that draws its own pictures, so no test captures the screen or brings up the
// desktop's picker.
class GeneratedScreenSource final : public ScreenSource {
public:
    enum class Script {
        // A new picture every 50 milliseconds until stopped.
        moving,
        // One picture, then nothing: a screen that stands still.
        still,
        // The whole picture moves up as a scrolled page does, until rest().
        scrolling,
        // So many pictures, then the capture ends by itself.
        ending,
        // The person closes the picker.
        nothingPicked,
        // The person never decides.
        waiting,
    };

    static constexpr int defaultWidth = 640;
    static constexpr int defaultHeight = 360;

    explicit GeneratedScreenSource(Script script, int width = defaultWidth,
                                   int height = defaultHeight, int endAfter = 10)
        : script_(script), width_(width), height_(height), endAfter_(endAfter) {}

    ~GeneratedScreenSource() override { halt(); }

    bool start(std::function<void(const ScreenPicture&)> onPicture,
               std::function<void()> onEnded) override {
        halt();
        std::unique_lock lock(mutex_);
        ++startCount_;
        if (script_ == Script::nothingPicked) return false;
        isStopping_ = false;
        if (script_ == Script::waiting) {
            stopped_.wait(lock, [this] { return isStopping_; });
            return false;
        }
        thread_ = std::thread([this, onPicture = std::move(onPicture),
                               onEnded = std::move(onEnded)] { draw(onPicture, onEnded); });
        return true;
    }

    void stop() override {
        {
            std::lock_guard lock(mutex_);
            ++stopCount_;
        }
        halt();
    }

    void setRate(int picturesPerSecond) override {
        std::lock_guard lock(mutex_);
        rate_ = picturesPerSecond;
    }

    // Ends the scrolling: nothing new comes from here on, and the share goes on.
    void rest() {
        std::lock_guard lock(mutex_);
        isResting_ = true;
    }

    // The most pictures a second the engine asked for. This source draws 20 whatever it is.
    int rate() {
        std::lock_guard lock(mutex_);
        return rate_;
    }
    int startCount() {
        std::lock_guard lock(mutex_);
        return startCount_;
    }
    int stopCount() {
        std::lock_guard lock(mutex_);
        return stopCount_;
    }

private:
    void draw(const std::function<void(const ScreenPicture&)>& onPicture,
              const std::function<void()>& onEnded) {
        for (int count = 0;; ++count) {
            auto pixels = generatedPicture(count, width_, height_);
            if (script_ == Script::scrolling)
                std::rotate(pixels.begin(),
                            pixels.begin() + std::ptrdiff_t(count * 12 % height_) * width_ * 4,
                            pixels.end());
            onPicture({width_, height_, width_ * 4, pixels.data()});
            if (script_ == Script::ending && count + 1 == endAfter_) return onEnded();
            std::unique_lock lock(mutex_);
            const auto stopping = [this] { return isStopping_; };
            if (script_ == Script::still || isResting_) return stopped_.wait(lock, stopping);
            if (stopped_.wait_for(lock, std::chrono::milliseconds(50), stopping)) return;
        }
    }

    void halt() {
        std::thread drawing;
        {
            std::lock_guard lock(mutex_);
            isStopping_ = true;
            drawing = std::move(thread_);
        }
        stopped_.notify_all();
        if (drawing.joinable()) drawing.join();
    }

    const Script script_;
    const int width_;
    const int height_;
    const int endAfter_;
    std::mutex mutex_;
    std::condition_variable stopped_;
    bool isStopping_ = false;
    bool isResting_ = false;
    int startCount_ = 0;
    int stopCount_ = 0;
    int rate_ = 30;
    std::thread thread_;
};

}  // namespace kannu::test
