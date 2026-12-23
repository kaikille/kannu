#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <map>
#include <set>
#include <string>

#include "relay_proof.h"

// When a group's relays count as having answered, as src/docs/design.md has it, over values that
// Marmot could give.
namespace kannu {
namespace {

using namespace std::chrono_literals;
using Groups = std::set<std::string>;
using Time = RelayProof::Time;

// A proof whose looks come every tenth of a second, by a clock the test moves.
struct Proof {
    explicit Proof(const Groups& groupIds = {"a", "b"}, const Groups& listedBefore = {})
        : proof(groupIds, listedBefore, now) {
        for (const auto& id : groupIds) groups[id] = {false, true, true, 1};
    }

    void look(Time after = 100ms, Time taking = 0ms) {
        now += after;
        RelayProof::Look look{now, now + taking, isRenewed, groups};
        now += taking;
        proof.add(look);
    }
    void lookFor(Time time) {
        for (const auto end = now + time; now < end;) look();
    }
    // Lists a group once, as Marmot does until its relays have answered.
    void answer(const std::string& id) {
        groups[id].isListed = true;
        look();
        groups[id].isListed = false;
        look();
    }

    Time now = 1h;
    bool isRenewed = true;
    std::map<std::string, RelayProof::Group> groups;
    RelayProof proof;
};

TEST(RelayProof, aGroupCountsOnceItWasQuietForThreeSeconds) {
    Proof run({"a"});
    run.answer("a");
    run.lookFor(2800ms);
    EXPECT_TRUE(run.proof.proven().empty());
    EXPECT_FALSE(run.proof.isOver());
    run.look();
    EXPECT_EQ(run.proof.proven(), Groups{"a"});
    EXPECT_TRUE(run.proof.isOver());
}

TEST(RelayProof, ofTwoGroupsTheOneWithASilentRelayDoesNotCount) {
    Proof run;
    run.groups["b"].isListed = true;
    run.answer("a");
    run.lookFor(9700ms);
    EXPECT_EQ(run.proof.proven(), Groups{"a"});
    EXPECT_FALSE(run.proof.isOver());
    run.lookFor(200ms);
    EXPECT_TRUE(run.proof.isOver());
    EXPECT_EQ(run.proof.proven(), Groups{"a"});
}

TEST(RelayProof, aGroupThatWasNeverListedDoesNotCount) {
    Proof run;
    run.answer("a");
    run.lookFor(1700ms);
    EXPECT_TRUE(run.proof.unlisted().empty());
    run.look();
    EXPECT_EQ(run.proof.unlisted(), Groups{"b"});
    run.proof.connectedAgain(run.now);
    run.lookFor(3s);
    // Its relay is connected once more and no oftener.
    EXPECT_TRUE(run.proof.unlisted().empty());
    EXPECT_EQ(run.proof.proven(), Groups{"a"});
    run.lookFor(6s);
    EXPECT_TRUE(run.proof.isOver());
    EXPECT_EQ(run.proof.proven(), Groups{"a"});
}

TEST(RelayProof, aGroupListedAfterItsSecondConnectionCounts) {
    Proof run({"a"});
    run.lookFor(2s);
    ASSERT_EQ(run.proof.unlisted(), Groups{"a"});
    run.proof.connectedAgain(run.now);
    run.look();
    // Between two looks.
    run.proof.list({"a"});
    EXPECT_FALSE(run.proof.isWaitingForListing());
    run.proof.list({});
    run.look();
    run.lookFor(3s);
    EXPECT_EQ(run.proof.proven(), Groups{"a"});
}

TEST(RelayProof, aListingIsLookedForInTheTwoSecondsAfterEachConnection) {
    Proof run({"a"});
    run.lookFor(1900ms);
    EXPECT_TRUE(run.proof.isWaitingForListing());
    run.look();
    EXPECT_FALSE(run.proof.isWaitingForListing());
    run.proof.connectedAgain(run.now);
    EXPECT_TRUE(run.proof.isWaitingForListing());
}

TEST(RelayProof, aConnectionIsMadeAtTheStartOfASecond) {
    EXPECT_EQ(RelayProof::untilConnecting(1766480000000ms), 0ms);
    EXPECT_EQ(RelayProof::untilConnecting(1766480000100ms), 0ms);
    EXPECT_EQ(RelayProof::untilConnecting(1766480000101ms), 899ms);
    EXPECT_EQ(RelayProof::untilConnecting(1766480000999ms), 1ms);
}

TEST(RelayProof, aListingFromBeforeTheNewConnectionSaysNothing) {
    Proof run({"a"}, {"a"});
    run.groups["a"].isListed = true;
    run.lookFor(2500ms);
    EXPECT_TRUE(run.proof.unlisted().empty());
    run.groups["a"].isListed = false;
    run.lookFor(4s);
    EXPECT_TRUE(run.proof.proven().empty());
    EXPECT_EQ(run.proof.unlisted(), Groups{"a"});
    run.answer("a");
    run.lookFor(3s);
    EXPECT_EQ(run.proof.proven(), Groups{"a"});
}

TEST(RelayProof, whatIsNotQuietStartsTheThreeSecondsAgain) {
    const auto isStillProvenAfter = [](const auto& change) {
        Proof run;
        run.answer("a");
        run.lookFor(3s);
        EXPECT_EQ(run.proof.proven(), Groups{"a"});
        change(run);
        const bool isStill = run.proof.proven().contains("a");
        // Nor is it proven before another three seconds have passed.
        run.lookFor(2900ms);
        if (!isStill) EXPECT_TRUE(run.proof.proven().empty());
        run.look();
        EXPECT_EQ(run.proof.proven(), Groups{"a"});
        return isStill;
    };
    EXPECT_TRUE(isStillProvenAfter([](Proof& run) { run.look(); }));
    const auto once = [](auto change, auto undo) {
        return [=](Proof& run) {
            change(run);
            run.look();
            undo(run);
        };
    };
    EXPECT_FALSE(isStillProvenAfter(once([](Proof& run) { run.groups["a"].isListed = true; },
                                         [](Proof& run) { run.groups["a"].isListed = false; })));
    EXPECT_FALSE(isStillProvenAfter(once([](Proof& run) { run.groups["a"].isConnected = false; },
                                         [](Proof& run) { run.groups["a"].isConnected = true; })));
    EXPECT_FALSE(
        isStillProvenAfter(once([](Proof& run) { run.groups["a"].takesChangesIn = false; },
                                [](Proof& run) { run.groups["a"].takesChangesIn = true; })));
    EXPECT_FALSE(isStillProvenAfter(
        once([](Proof& run) { run.isRenewed = false; }, [](Proof& run) { run.isRenewed = true; })));
    // Marmot took in a change, and the next one may be on its way.
    EXPECT_FALSE(isStillProvenAfter([](Proof& run) {
        run.groups["a"].epoch = 2;
        run.look();
    }));
    EXPECT_FALSE(isStillProvenAfter([](Proof& run) { run.proof.startAgain(run.now); }));
}

TEST(RelayProof, aGapBetweenTwoLooksStartsEveryGroupAgain) {
    for (const auto& [gap, isStill] : {std::pair{1000ms, true}, std::pair{1100ms, false}}) {
        Proof run;
        run.answer("a");
        run.lookFor(2900ms);
        run.look(gap);
        EXPECT_EQ(run.proof.proven().contains("a"), isStill);
        run.lookFor(3s);
        EXPECT_EQ(run.proof.proven(), Groups{"a"});
    }
}

TEST(RelayProof, theTimeALookTakesIsNotQuiet) {
    Proof run({"a"});
    run.answer("a");
    // What was read last may have changed right after.
    for (int i = 0; i < 4; ++i) run.look(0ms, 800ms);
    EXPECT_TRUE(run.proof.proven().empty());
    run.look(0ms, 800ms);
    EXPECT_EQ(run.proof.proven(), Groups{"a"});
}

TEST(RelayProof, aSleepEndsTheProofWithNothing) {
    Proof run;
    run.answer("a");
    run.lookFor(3s);
    ASSERT_EQ(run.proof.proven(), Groups{"a"});
    run.look(5100ms);
    EXPECT_TRUE(run.proof.isOver());
    EXPECT_TRUE(run.proof.proven().empty());
    // Also with time left for three quiet seconds.
    Proof early;
    early.answer("a");
    early.look(5100ms);
    early.lookFor(3500ms);
    EXPECT_TRUE(early.proof.proven().empty());
}

TEST(RelayProof, nothingIsProvenAfterTenSeconds) {
    Proof run;
    run.answer("a");
    run.lookFor(6800ms);
    run.answer("b");
    // Three seconds after b was last listed, the ten are over.
    run.lookFor(2800ms);
    EXPECT_FALSE(run.proof.isOver());
    run.look();
    EXPECT_TRUE(run.proof.isOver());
    EXPECT_EQ(run.proof.proven(), Groups{"a"});

    // What was proven in time is so no longer when the last look finds something new.
    Proof other;
    other.answer("a");
    other.lookFor(9800ms);
    EXPECT_EQ(other.proof.proven(), Groups{"a"});
    other.groups["a"].epoch = 2;
    other.look();
    EXPECT_TRUE(other.proof.isOver());
    EXPECT_TRUE(other.proof.proven().empty());
}

TEST(RelayProof, saysWhenMarmotKeepsChangesBackInAGroupWhoseRelaysAnswered) {
    Proof run;
    run.groups["a"].takesChangesIn = false;
    run.look();
    EXPECT_FALSE(run.proof.isHeldBack());
    run.answer("a");
    EXPECT_TRUE(run.proof.isHeldBack());
    run.groups["a"].takesChangesIn = true;
    run.look();
    EXPECT_FALSE(run.proof.isHeldBack());
}

}  // namespace
}  // namespace kannu
