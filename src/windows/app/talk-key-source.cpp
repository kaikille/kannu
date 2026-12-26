#include "pch.h"

#include "talk-key-source.h"

#include <hidusage.h>

namespace kannu::app {

namespace {

using kannu::win::TalkKey;

// The left and the right one of a pair have one virtual key in raw input and two everywhere else.
int sided(int virtualKey, uint16_t code) {
    if (virtualKey != VK_SHIFT && virtualKey != VK_CONTROL && virtualKey != VK_MENU)
        return virtualKey;
    return static_cast<int>(MapVirtualKeyW(code, MAPVK_VSC_TO_VK_EX));
}

}  // namespace

void RawTalkKeySource::onMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_WTSSESSION_CHANGE &&
        (wParam == WTS_SESSION_LOCK || wParam == WTS_CONSOLE_DISCONNECT ||
         wParam == WTS_REMOTE_DISCONNECT))
        lost();
    if (message != WM_INPUT) return;
    RAWINPUT input;
    UINT size = sizeof(input);
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, &input, &size,
                        sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1))
        return;
    if (input.header.dwType == RIM_TYPEKEYBOARD) read(input.data.keyboard);
    if (input.header.dwType == RIM_TYPEMOUSE) read(input.data.mouse);
}

// As in Microsoft's example for RAWKEYBOARD.
void RawTalkKeySource::read(const RAWKEYBOARD& keyboard) {
    if (keyboard.MakeCode == KEYBOARD_OVERRUN_MAKE_CODE || keyboard.VKey >= UCHAR_MAX) return;
    uint16_t code = keyboard.MakeCode & 0x7F;
    if (keyboard.Flags & RI_KEY_E0) code |= 0xE000;
    if (keyboard.Flags & RI_KEY_E1) code |= 0xE100;
    // A program that presses keys may leave the scan code out.
    if (!keyboard.MakeCode)
        code = static_cast<uint16_t>(MapVirtualKeyW(keyboard.VKey, MAPVK_VK_TO_VSC_EX));
    turned({{TalkKey::Device::keyboard, code},
            !(keyboard.Flags & RI_KEY_BREAK),
            sided(keyboard.VKey, code)});
}

void RawTalkKeySource::read(const RAWMOUSE& mouse) {
    struct Button {
        uint16_t number;
        USHORT down;
        USHORT up;
        int virtualKey;
    };
    static constexpr Button buttons[] = {
        {3, RI_MOUSE_MIDDLE_BUTTON_DOWN, RI_MOUSE_MIDDLE_BUTTON_UP, VK_MBUTTON},
        {4, RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_4_UP, VK_XBUTTON1},
        {5, RI_MOUSE_BUTTON_5_DOWN, RI_MOUSE_BUTTON_5_UP, VK_XBUTTON2}};
    for (const auto& [number, down, up, virtualKey] : buttons)
        if (mouse.usButtonFlags & (down | up))
            turned({{TalkKey::Device::mouse, number},
                    (mouse.usButtonFlags & down) != 0,
                    virtualKey});
}

void RawTalkKeySource::listen(Listening listening) {
    const bool picks = listening == Listening::toPick;
    const bool toBoth = picks || listening == Listening::toBoth;
    listen(HID_USAGE_GENERIC_KEYBOARD, isKeyboardOn_, toBoth || listening == Listening::toKeyboard,
           !picks);
    listen(HID_USAGE_GENERIC_MOUSE, isMouseOn_, toBoth || listening == Listening::toMouse, !picks);
}

void RawTalkKeySource::listen(USHORT usage, bool& isListening, bool listens, bool alsoBehind) {
    if (!listens && !isListening) return;
    RAWINPUTDEVICE device{HID_USAGE_PAGE_GENERIC, usage, 0, window_};
    if (!listens)
        device = {HID_USAGE_PAGE_GENERIC, usage, RIDEV_REMOVE, nullptr};
    else if (alsoBehind)
        device.dwFlags = RIDEV_INPUTSINK;
    if (RegisterRawInputDevices(&device, 1, sizeof(device))) isListening = listens;
}

// Windows says no as well while the locked screen, the administrator question or a program that
// runs as administrator is in front.
bool RawTalkKeySource::isDown(int id) const { return id == 0 || GetAsyncKeyState(id) < 0; }

}  // namespace kannu::app
