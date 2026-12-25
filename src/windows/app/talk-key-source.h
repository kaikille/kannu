#pragma once

#include "kannu/win/talk_keys.h"

namespace kannu::app {

// The keyboard's and the mouse's raw input, which tells of a key also while another program is in
// front and leaves it to that program. Not from one that runs as administrator, which Windows
// keeps from Kannu.
class RawTalkKeySource final : public kannu::win::TalkKeySource {
public:
    // The window that Windows tells, before anything is listened to.
    void setWindow(HWND window) { window_ = window; }
    // Call with each message that window gets. The window handles it too.
    void onMessage(UINT message, WPARAM wParam, LPARAM lParam);

    void listen(Listening listening) override;
    bool isDown(int id) const override;

private:
    void listen(USHORT usage, bool& isListening, bool listens, bool alsoBehind);
    void read(const RAWKEYBOARD& keyboard);
    void read(const RAWMOUSE& mouse);

    HWND window_ = nullptr;
    bool isKeyboardOn_ = false;
    bool isMouseOn_ = false;
};

}  // namespace kannu::app
