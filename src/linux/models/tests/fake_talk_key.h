#pragma once

#include "kannu/models/talk_key.h"

namespace kannu::test {

// A key that nobody has to hold.
class FakeTalkKey final : public models::TalkKey {
public:
    // The key was given to the desktop before; else the desktop is still asked for it.
    void listen() override {
        isListening = true;
        set(isGiven ? Access::ready : Access::asking, isGiven ? "F8" : "");
    }
    void stop() override {
        isListening = false;
        set(Access::off);
    }
    void choose() override { ++choosings; }

    void answer(Access access, const QString& name = {}, bool canChoose = false) {
        set(access, name, canChoose);
    }

    bool isGiven = true;
    bool isListening = false;
    int choosings = 0;
};

}  // namespace kannu::test
