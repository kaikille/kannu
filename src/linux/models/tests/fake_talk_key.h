#pragma once

#include "kannu/models/talk_key.h"

namespace kannu::test {

// Keys that nobody has to hold.
class FakeTalkKey final : public models::TalkKey {
public:
    // The keys were given to the desktop before; else the desktop is still asked for them.
    void listen(Wanted wanted) override {
        isListening = true;
        set({wanted, isGiven ? Access::ready : Access::asking, isGiven ? given(wanted) : Names{},
             false});
    }
    void stop() override {
        isListening = false;
        set({});
    }
    void choose() override { ++choosings; }

    // What the desktop says of the keys that are wanted, whose names it gives in the order of Use.
    void answer(Access access, const Names& names = {}, bool canChoose = false) {
        set({state().wanted, access, names, canChoose});
    }

    bool isGiven = true;
    bool isListening = false;
    int choosings = 0;

private:
    static Names given(Wanted wanted) {
        return {wanted.talk ? "F8" : "", wanted.switches ? "F9" : "", wanted.switches ? "F10" : ""};
    }
};

}  // namespace kannu::test
