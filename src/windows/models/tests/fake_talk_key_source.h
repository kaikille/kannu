#pragma once

#include <optional>
#include <vector>

#include "kannu/win/talk_keys.h"

namespace kannu::win::test {

// A keyboard and a mouse that the test presses, heard only as far as the model listens.
class FakeTalkKeySource final : public TalkKeySource {
public:
    void listen(Listening listening) override {
        this->listening = listening;
        asked.push_back(listening);
    }
    bool isDown(int id) const override {
        ++looks;
        return id == down;
    }

    // Another layout numbers the same key otherwise.
    void press(const TalkKey& key, int layout = 0) {
        down = key.code + layout;
        tell({key, true, *down});
    }
    void release(const TalkKey& key) {
        down.reset();
        tell({key, false, key.code});
    }
    // The key comes up where Kannu is told nothing.
    void releaseUnseen() { down.reset(); }

    Listening listening = Listening::no;
    std::vector<Listening> asked;
    std::optional<int> down;
    mutable int looks = 0;

private:
    void tell(const Turn& turn) {
        const bool isMouse = turn.key.device == TalkKey::Device::mouse;
        if (listening == Listening::toPick || listening == Listening::toBoth ||
            listening == (isMouse ? Listening::toMouse : Listening::toKeyboard))
            turned(turn);
    }
};

}  // namespace kannu::win::test
