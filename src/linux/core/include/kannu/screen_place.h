#pragma once

namespace kannu {

// Where the screen a person watches is shown. It starts in the room, and is there again for the
// next one.
class ScreenPlace {
public:
    enum class Place { room, ownWindow, fullScreen };

    Place now() const { return now_; }
    void bringBack() { now_ = beforeFull_ = Place::room; }
    void moveOut() { now_ = beforeFull_ = Place::ownWindow; }
    // From the full screen it goes back to where it was.
    void switchFullScreen() {
        now_ = now_ == Place::fullScreen ? beforeFull_ : Place::fullScreen;
    }

private:
    Place now_ = Place::room;
    Place beforeFull_ = Place::room;
};

}  // namespace kannu
