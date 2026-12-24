#include "message_history.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <deque>
#include <map>
#include <numeric>
#include <set>

namespace kannu {

namespace {

using Ids = std::vector<int>;
using Page = MessageHistory::Page;
using Span = MessageHistory::Span;

Ids range(int from, int to) {
    Ids ids(static_cast<std::size_t>(to - from));
    std::iota(ids.begin(), ids.end(), from);
    return ids;
}

Ids operator+(Ids left, const Ids& right) {
    left.insert(left.end(), right.begin(), right.end());
    return left;
}

// A chat's stored rows and the window on the newest of them, as Marmot keeps them.
class Timeline {
public:
    struct Newest {
        Ids ids;
        bool hasOlder = false;
    };

    explicit Timeline(int count, std::size_t window = 4, std::size_t page = 3)
        : ids(range(0, count)), texts(ids.begin(), ids.end()), window_(window), page_(page) {}

    Ids ids;
    // The rows a chat view draws. Every other one is a voice room's event.
    std::set<int> texts;
    // What an edit changed the text of a row to.
    std::map<int, std::string> edits;
    int reads = 0;
    std::size_t rowsRead = 0;
    bool fails = false;
    // The read that fails, as all after it do.
    std::optional<int> failsFrom;
    // A row that goes right before a read, by that read's number.
    std::optional<std::pair<int, int>> goes;
    // A page that holds a row from before this one cannot be read.
    std::optional<int> damagedBefore;

    MessageHistory::Read read() {
        return [this](const Span& span) {
            const Page page = pageOf(span);
            rowsRead += page.rows.size();
            return page;
        };
    }

    // Stores new rows right after another one, or before all when there is none.
    void insert(const Ids& added, std::optional<int> after) {
        insertAt(added, after ? indexOf(*after) + 1 : 0);
    }
    void insertAt(const Ids& added, std::size_t index) {
        ids.insert(ids.begin() + static_cast<std::ptrdiff_t>(index), added.begin(), added.end());
        texts.insert(added.begin(), added.end());
    }
    void take(int id) { std::erase(ids, id); }
    // Gives a row another place, as Marmot does with an own message a relay took late.
    void move(int id, int after) {
        take(id);
        insert({id}, after);
    }

    // Tells the history that a row is new or has changed.
    bool tell(int id, MessageHistory& history) { return history.update(row(id), read()); }

    // What Marmot's window holds now.
    Newest newest() const {
        const std::size_t count = std::min(window_, ids.size());
        return {Ids(ids.end() - static_cast<std::ptrdiff_t>(count), ids.end()),
                window_ < ids.size()};
    }
    void moveWindow(MessageHistory& history) { moveWindow(history, newest()); }
    void moveWindow(MessageHistory& history, const Newest& newest) {
        history.windowMoved(rows(newest.ids.begin(), newest.ids.end()), newest.hasOlder, read());
    }

    // A history that holds one page of older rows beside the window.
    MessageHistory opened() {
        MessageHistory history;
        moveWindow(history);
        history.loadOlder(read());
        reads = 0;
        return history;
    }

private:
    MessageHistory::Row row(int id) const {
        const std::string text = std::to_string(id);
        MessageHistory::Row row{{text, static_cast<std::uint64_t>(id)}, std::nullopt};
        if (!texts.contains(id)) return row;
        row.message.emplace();
        row.message->id = text;
        const auto edit = edits.find(id);
        row.message->content = edit == edits.end() ? "hello" : edit->second;
        return row;
    }
    MessageHistory::Rows rows(Ids::const_iterator from, Ids::const_iterator to) const {
        MessageHistory::Rows rows;
        std::transform(from, to, std::back_inserter(rows), [&](int id) { return row(id); });
        return rows;
    }
    std::size_t indexOf(int id) const {
        const auto found = std::ranges::find(ids, id);
        if (found == ids.end()) throw Error(Error::Code::other, "the row is gone");
        return static_cast<std::size_t>(found - ids.begin());
    }
    Page pageOf(const Span& span) {
        ++reads;
        if (goes && reads == goes->second) take(goes->first);
        if (fails || (failsFrom && reads >= *failsFrom))
            throw Error(Error::Code::other, "the store cannot be read");
        if (span.kind == Span::Kind::last)
            return {rows(ids.empty() ? ids.end() : ids.end() - 1, ids.end()), ids.size() > 1};
        const auto index = static_cast<std::ptrdiff_t>(indexOf(std::stoi(span.position.id)));
        const auto most = static_cast<std::ptrdiff_t>(span.isNearest ? 1 : page_);
        if (span.kind == Span::Kind::after) {
            const auto left = static_cast<std::ptrdiff_t>(ids.size()) - index - 1;
            return {rows(ids.begin() + index + 1, ids.begin() + index + 1 + std::min(most, left)),
                    true};
        }
        const std::ptrdiff_t from = std::max<std::ptrdiff_t>(index - most, 0);
        const auto isDamaged = [&](int id) { return damagedBefore && id < *damagedBefore; };
        if (std::any_of(ids.begin() + from, ids.begin() + index, isDamaged))
            throw Error(Error::Code::other, "the page is damaged");
        return {rows(ids.begin() + from, ids.begin() + index), from > 0};
    }

    std::size_t window_;
    std::size_t page_;
};

Ids drawn(const MessageHistory::Rows& rows) {
    Ids ids;
    for (const auto& row : rows)
        if (row.message) ids.push_back(std::stoi(row.message->id));
    return ids;
}

// Every message the chat shows: the history's and then the window's.
Ids shown(const MessageHistory& history) { return drawn(history.all()); }

Ids withText(const MessageHistory& history, const std::string& text) {
    Ids ids;
    for (const auto& row : history.older())
        if (row.message && row.message->content == MessageContent(text))
            ids.push_back(std::stoi(row.message->id));
    return ids;
}

// Draws what the generator of the Apple tests draws, so that a seed is the same case in both.
struct SeededGenerator {
    std::uint64_t state;

    std::uint64_t next() {
        state += 0x9E37'79B9'7F4A'7C15;
        std::uint64_t mixed = state;
        mixed = (mixed ^ (mixed >> 30)) * 0xBF58'476D'1CE4'E5B9;
        mixed = (mixed ^ (mixed >> 27)) * 0x94D0'49BB'1331'11EB;
        return mixed ^ (mixed >> 31);
    }
    std::size_t below(std::size_t end) {
        const std::uint64_t drawn = next();
        const std::uint64_t low = (drawn & 0xFFFF'FFFF) * end >> 32;
        return static_cast<std::size_t>(((drawn >> 32) * end + low) >> 32);
    }
    bool flip() { return (next() >> 17 & 1) == 0; }
};

}  // namespace

TEST(MessageHistory, olderRowsAreReadPageByPageToTheFirst) {
    Timeline timeline(10);
    MessageHistory history;
    timeline.moveWindow(history);
    EXPECT_TRUE(history.hasOlder());
    EXPECT_EQ(shown(history), range(6, 10));
    EXPECT_EQ(history.loadOlder(timeline.read()), 3);
    EXPECT_EQ(shown(history), range(3, 10));
    EXPECT_EQ(history.loadOlder(timeline.read()), 3);
    EXPECT_EQ(shown(history), range(0, 10));
    EXPECT_FALSE(history.hasOlder());
    EXPECT_EQ(history.loadOlder(timeline.read()), std::nullopt);
    EXPECT_EQ(timeline.reads, 2);
}

TEST(MessageHistory, aPageOfVoiceRoomEventsHoldsNoMessageButGoesOn) {
    Timeline timeline(10);
    timeline.texts = {0, 1};
    MessageHistory history;
    timeline.moveWindow(history);
    EXPECT_EQ(history.loadOlder(timeline.read()), 0);
    EXPECT_TRUE(history.hasOlder());
    EXPECT_EQ(history.loadOlder(timeline.read()), 2);
    EXPECT_EQ(shown(history), (Ids{0, 1}));
}

TEST(MessageHistory, rowsNewMessagesPushOutOfTheWindowStayInTheChat) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    // More than a page and more than a window at once.
    timeline.insert(range(10, 18), 9);
    timeline.moveWindow(history);
    EXPECT_EQ(shown(history), range(3, 18));
    EXPECT_TRUE(history.hasOlder());
}

TEST(MessageHistory, aWindowThatMovesBackRepeatsNoMessage) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    // A failed message is discarded, and the window takes an older row in for it.
    timeline.ids.pop_back();
    timeline.moveWindow(history);
    EXPECT_EQ(shown(history), range(3, 9));
}

TEST(MessageHistory, aMessageTheWindowHoldsIsNotShownAmongTheOlderOnesToo) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    timeline.moveWindow(history, {{6, 7, 8, 9, 4}, true});
    EXPECT_EQ(shown(history), (Ids{3, 5, 6, 7, 8, 9, 4}));
}

TEST(MessageHistory, nothingIsReadWhileTheWindowStays) {
    Timeline timeline(10);
    MessageHistory history;
    timeline.moveWindow(history);
    timeline.moveWindow(history);
    EXPECT_EQ(timeline.reads, 0);
    history.loadOlder(timeline.read());
    timeline.moveWindow(history);
    EXPECT_EQ(timeline.reads, 1);
}

// The rows the window held are what a person further up looks at.
TEST(MessageHistory, rowsStayWithNoOlderOnesHeldToo) {
    for (int count : {1, 8}) {
        Timeline timeline(10);
        MessageHistory history;
        timeline.moveWindow(history);
        timeline.insert(range(10, 10 + count), 9);
        timeline.moveWindow(history);
        EXPECT_EQ(shown(history), range(6, 10 + count));
        EXPECT_TRUE(history.hasOlder());
    }
}

TEST(MessageHistory, aGapThatCannotBeReadKeepsTheRowsAndIsReadLater) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    timeline.insert(range(10, 18), 9);
    timeline.fails = true;
    timeline.moveWindow(history);
    EXPECT_EQ(shown(history), range(3, 10) + range(14, 18));
    EXPECT_EQ(history.failure(), Error(Error::Code::other, "the store cannot be read"));
    timeline.insert({18}, 17);
    timeline.moveWindow(history);
    EXPECT_EQ(shown(history), range(3, 10) + range(14, 19));
    timeline.fails = false;
    timeline.moveWindow(history);
    EXPECT_EQ(shown(history), range(3, 19));
    EXPECT_FALSE(history.failure());
    EXPECT_TRUE(history.hasOlder());
}

TEST(MessageHistory, aRowThatMovedToTheEndStaysUntilTheWindowHasIt) {
    Timeline timeline(10);
    MessageHistory history;
    timeline.moveWindow(history);
    timeline.ids = {0, 1, 2, 3, 4, 5, 7, 8, 9, 10, 6};
    timeline.texts.insert(10);
    timeline.moveWindow(history, {{7, 8, 9, 10}, true});
    EXPECT_EQ(shown(history), range(6, 11));
    timeline.moveWindow(history);
    const Ids all = shown(history);
    ASSERT_GE(all.size(), 5u);
    EXPECT_EQ(Ids(all.end() - 5, all.end()), (Ids{7, 8, 9, 10, 6}));
}

TEST(MessageHistory, aFirstRowThatIsGoneIsTheOnlyOneDropped) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    timeline.take(3);
    EXPECT_EQ(history.loadOlder(timeline.read()), 3);
    EXPECT_EQ(shown(history), (Ids{0, 1, 2, 4, 5, 6, 7, 8, 9}));
}

TEST(MessageHistory, aPageThatCannotBeReadEndsTheReadingAndKeepsTheRows) {
    Timeline timeline(20);
    timeline.damagedBefore = 9;
    MessageHistory history;
    timeline.moveWindow(history);
    EXPECT_EQ(history.loadOlder(timeline.read()), 3);
    EXPECT_EQ(history.loadOlder(timeline.read()), 3);
    EXPECT_THROW(history.loadOlder(timeline.read()), Error);
    EXPECT_EQ(drawn(history.older()), range(10, 16));
    EXPECT_TRUE(history.hasOlder());
}

TEST(MessageHistory, aPageWithNoRowsEndsTheReading) {
    Timeline timeline(10);
    MessageHistory history;
    timeline.moveWindow(history);
    EXPECT_EQ(history.loadOlder([](const Span&) { return Page{{}, true}; }), 0);
    EXPECT_FALSE(history.hasOlder());
}

TEST(MessageHistory, aFailureAtTheWindowItselfIsPassedOn) {
    Timeline timeline(10);
    MessageHistory history;
    timeline.moveWindow(history);
    timeline.fails = true;
    EXPECT_THROW(history.loadOlder(timeline.read()), Error);
    EXPECT_TRUE(history.hasOlder());
}

TEST(MessageHistory, aDiscardedMessageLeavesTheOlderRowsToo) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    EXPECT_TRUE(history.remove("4", timeline.read()));
    EXPECT_EQ(shown(history), (Ids{3, 5, 6, 7, 8, 9}));
}

// Rows that change in the store

TEST(MessageHistory, aMessageThatComesLateStandsAmongTheOlderOnes) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    timeline.insert({40}, 4);
    timeline.moveWindow(history);
    EXPECT_TRUE(timeline.tell(40, history));
    EXPECT_EQ(shown(history), (Ids{3, 4, 40, 5, 6, 7, 8, 9}));
}

TEST(MessageHistory, oneRightBeforeTheWindowIsShownToo) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    timeline.insert({50}, 5);
    EXPECT_TRUE(timeline.tell(50, history));
    EXPECT_EQ(shown(history), (Ids{3, 4, 5, 50, 6, 7, 8, 9}));
}

TEST(MessageHistory, severalThatComeLateTogetherAreAllShownOnce) {
    for (const Ids& told : {Ids{40, 41, 42}, Ids{42, 41, 40}}) {
        Timeline timeline(10);
        MessageHistory history = timeline.opened();
        timeline.insert({40, 41, 42}, 4);
        for (int id : told) timeline.tell(id, history);
        EXPECT_EQ(shown(history), (Ids{3, 4, 40, 41, 42, 5, 6, 7, 8, 9}));
    }
}

TEST(MessageHistory, anOwnMessageARelayTookLateMovesToItsPlace) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    timeline.move(9, 4);
    // Marmot's window has not said so yet, or says so first.
    MessageHistory said = history;
    EXPECT_TRUE(timeline.tell(9, history));
    timeline.moveWindow(history);
    EXPECT_EQ(shown(history), (Ids{3, 4, 9, 5, 6, 7, 8}));
    timeline.moveWindow(said);
    EXPECT_TRUE(timeline.tell(9, said));
    EXPECT_EQ(shown(said), (Ids{3, 4, 9, 5, 6, 7, 8}));
}

TEST(MessageHistory, aRowThatMovesAmongTheOlderOnesStandsThereOnce) {
    struct Move {
        int id;
        int after;
        Ids shown;
    };
    for (const Move& move :
         {Move{5, 3, {3, 5, 4, 6, 7, 8, 9}}, Move{4, 7, {3, 5, 6, 7, 4, 8, 9}}}) {
        Timeline timeline(10);
        MessageHistory history = timeline.opened();
        timeline.move(move.id, move.after);
        EXPECT_TRUE(timeline.tell(move.id, history));
        timeline.moveWindow(history);
        EXPECT_EQ(shown(history), move.shown);
    }
}

TEST(MessageHistory, aChangedMessageIsReplacedWhereItStands) {
    for (int id : {3, 4, 5}) {
        Timeline timeline(10);
        MessageHistory history = timeline.opened();
        timeline.edits[id] = "edited";
        EXPECT_TRUE(timeline.tell(id, history));
        EXPECT_EQ(shown(history), range(3, 10));
        EXPECT_EQ(withText(history, "edited"), Ids{id});
        // A look at the row before it, and after the first one too.
        EXPECT_EQ(timeline.reads, id == 3 ? 2 : 1);
        // A store that cannot be read changes no place.
        timeline.edits[id] = "again";
        timeline.fails = true;
        EXPECT_TRUE(timeline.tell(id, history));
        EXPECT_EQ(shown(history), range(3, 10));
        EXPECT_EQ(withText(history, "again"), Ids{id});
    }
}

TEST(MessageHistory, aRowOfTheWindowIsNoneOfTheOlderOnes) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    for (int id : range(6, 10)) EXPECT_FALSE(timeline.tell(id, history));
    // A new message costs one look, and the window shows it.
    timeline.insert({10}, 9);
    const int reads = timeline.reads;
    EXPECT_FALSE(timeline.tell(10, history));
    EXPECT_EQ(timeline.reads, reads + 1);
    EXPECT_EQ(drawn(history.older()), range(3, 6));
}

TEST(MessageHistory, aMessageOlderThanAllIsReadWithTheNextPageOrIsTheFirst) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    timeline.insert({90, 91}, std::nullopt);
    EXPECT_FALSE(timeline.tell(90, history));
    EXPECT_FALSE(timeline.tell(91, history));
    EXPECT_EQ(history.loadOlder(timeline.read()), 3);
    EXPECT_EQ(history.loadOlder(timeline.read()), 2);
    EXPECT_FALSE(history.hasOlder());
    EXPECT_EQ(shown(history), (Ids{90, 91} + range(0, 10)));
    timeline.insert({80, 81}, std::nullopt);
    EXPECT_FALSE(timeline.tell(81, history));
    EXPECT_TRUE(timeline.tell(80, history));
    EXPECT_EQ(shown(history), (Ids{80, 81, 90, 91} + range(0, 10)));
}

TEST(MessageHistory, aRowThatMovedAndWasNotToldOfYetIsShownOnce) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    MessageHistory older = history;
    timeline.move(4, 7);
    timeline.insert({10, 11, 12}, 9);
    timeline.moveWindow(history);
    EXPECT_EQ(shown(history), (Ids{3, 5, 6, 7, 4, 8, 9, 10, 11, 12}));

    timeline.ids = range(0, 10);
    timeline.move(5, 1);
    older.loadOlder(timeline.read());
    EXPECT_EQ(shown(older), (Ids{1, 5, 2, 3, 4, 6, 7, 8, 9}));
}

TEST(MessageHistory, theOtherOlderRowsStayWhenTheFirstIsGone) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    timeline.take(3);
    timeline.insert({40}, 4);
    EXPECT_TRUE(timeline.tell(40, history));
    EXPECT_EQ(shown(history), (Ids{4, 40, 5, 6, 7, 8, 9}));
    EXPECT_TRUE(history.hasOlder());
}

TEST(MessageHistory, nothingIsReadForAChangeWhileNoOlderRowsAreHeld) {
    Timeline timeline(10);
    MessageHistory history;
    timeline.moveWindow(history);
    EXPECT_FALSE(timeline.tell(4, history));
    EXPECT_FALSE(history.remove("4", timeline.read()));
    EXPECT_EQ(timeline.reads, 0);
}

TEST(MessageHistory, theFirstRowOfTheWindowMovesAmongTheOlderOnes) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    EXPECT_FALSE(timeline.tell(6, history));
    timeline.move(6, 3);
    EXPECT_TRUE(timeline.tell(6, history));
    // The window still begins with it, and the ones after it are in neither if not here.
    EXPECT_EQ(drawn(history.older()), (Ids{3, 6, 4, 5}));
    timeline.moveWindow(history);
    EXPECT_EQ(shown(history), (Ids{3, 6, 4, 5, 7, 8, 9}));
}

TEST(MessageHistory, theFirstRowOfTheWindowMovesMoreThanAPageBack) {
    Timeline timeline(12);
    MessageHistory history = timeline.opened();
    history.loadOlder(timeline.read());
    timeline.move(8, 2);
    EXPECT_TRUE(timeline.tell(8, history));
    EXPECT_EQ(drawn(history.older()), (Ids{2, 8, 3, 4, 5, 6, 7}));
}

TEST(MessageHistory, theLastOlderRowMovesTogetherWithTheFirstOfTheWindow) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    timeline.ids = {0, 1, 2, 3, 4, 7, 5, 6, 8, 9};
    EXPECT_TRUE(timeline.tell(5, history));
    EXPECT_FALSE(timeline.tell(6, history));
    timeline.moveWindow(history);
    EXPECT_EQ(shown(history), (Ids{3, 4, 7, 5, 6, 8, 9}));
}

TEST(MessageHistory, aRowBeforeTheFirstOneIsThereToRead) {
    Timeline timeline(5);
    MessageHistory history = timeline.opened();
    EXPECT_FALSE(history.hasOlder());
    timeline.ids = {2, 0, 1, 3, 4};
    EXPECT_TRUE(timeline.tell(0, history));
    EXPECT_TRUE(history.hasOlder());
}

TEST(MessageHistory, rowsBehindAFirstOneThatMovedBackAreReadOnceItIsToldOf) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    timeline.move(3, 0);
    EXPECT_EQ(history.loadOlder(timeline.read()), 1);
    EXPECT_FALSE(history.hasOlder());
    EXPECT_TRUE(timeline.tell(3, history));
    EXPECT_EQ(shown(history), (Ids{0, 3, 1, 2, 4, 5, 6, 7, 8, 9}));
}

TEST(MessageHistory, rowsAreReadThatTheLastOneHadMovedPastAndBackBeforeItIsToldOf) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    timeline.insert(range(10, 14), 9);
    timeline.move(5, 7);
    timeline.moveWindow(history);
    timeline.move(5, 4);
    EXPECT_TRUE(timeline.tell(5, history));
    EXPECT_EQ(shown(history), range(3, 14));
}

TEST(MessageHistory, aRowToldOfBeforeTheOneInFrontOfItIsShownWhereverThatOneGoes) {
    for (const bool isRemoved : {false, true}) {
        Timeline timeline(10);
        MessageHistory history = timeline.opened();
        timeline.insert({20, 21}, 4);
        EXPECT_FALSE(timeline.tell(21, history));
        timeline.take(20);
        if (!isRemoved) timeline.insert({20}, 9);
        EXPECT_TRUE(isRemoved ? history.remove("20", timeline.read()) : timeline.tell(20, history));
        EXPECT_EQ(drawn(history.older()), (Ids{3, 4, 21, 5})) << isRemoved;
    }
}

TEST(MessageHistory, rowsPlacedByOneThatGoesBetweenTwoReadsAreStillRead) {
    for (int read = 1; read <= 4; ++read) {
        Timeline timeline(10);
        MessageHistory history = timeline.opened();
        timeline.insert({20, 21}, 4);
        EXPECT_FALSE(timeline.tell(21, history));
        timeline.goes = {20, timeline.reads + read};
        timeline.tell(20, history);
        EXPECT_FALSE(std::ranges::count(timeline.ids, 20)) << read;
        history.remove("20", timeline.read());
        EXPECT_EQ(drawn(history.older()), (Ids{3, 4, 21, 5})) << read;
        EXPECT_FALSE(history.failure()) << read;
    }
}

TEST(MessageHistory, aRowBeforeTheFirstOneIsThereToReadAlsoWhenTheOneBeforeItWentToTheEnd) {
    Timeline timeline(7);
    MessageHistory history = timeline.opened();
    timeline.insert({20, 21}, std::nullopt);
    EXPECT_FALSE(timeline.tell(21, history));
    timeline.move(20, 6);
    timeline.insert({22}, 20);
    EXPECT_FALSE(timeline.tell(22, history));
    EXPECT_FALSE(history.hasOlder());
    EXPECT_TRUE(timeline.tell(20, history));
    EXPECT_TRUE(history.hasOlder());
}

TEST(MessageHistory, aRowToldOfOnceItIsGoneAlreadyIsNoFailure) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    EXPECT_FALSE(timeline.tell(20, history));
    EXPECT_FALSE(history.failure());
    EXPECT_FALSE(history.remove("20", timeline.read()));
    EXPECT_EQ(shown(history), range(3, 10));
}

TEST(MessageHistory, moreIsThereToReadOnceTheOnlyOlderRowIsGone) {
    Timeline timeline(5);
    MessageHistory history = timeline.opened();
    EXPECT_FALSE(history.hasOlder());
    timeline.insert({20}, std::nullopt);
    timeline.take(0);
    EXPECT_TRUE(history.remove("0", timeline.read()));
    EXPECT_TRUE(history.hasOlder());
    EXPECT_EQ(history.loadOlder(timeline.read()), 1);
    EXPECT_EQ(shown(history), (Ids{20, 1, 2, 3, 4}));
}

TEST(MessageHistory, aRowKeptWhileTheStoreFailedIsShownOnceWhenAPageHoldsItToo) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    timeline.insert({10}, 9);
    timeline.fails = true;
    timeline.moveWindow(history);
    timeline.fails = false;
    timeline.move(6, 1);
    history.loadOlder(timeline.read());
    EXPECT_EQ(shown(history), (Ids{1, 6, 2, 3, 4, 5, 7, 8, 9, 10}));
}

TEST(MessageHistory, aRowTheStoreFailedOnIsShownOnceWhenItBecomesTheFirst) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    timeline.insert({10}, 9);
    timeline.fails = true;
    timeline.moveWindow(history);
    timeline.fails = false;
    history.loadOlder(timeline.read());
    timeline.take(6);
    timeline.insert({6}, std::nullopt);
    timeline.failsFrom = timeline.reads + 2;
    EXPECT_TRUE(timeline.tell(6, history));
    EXPECT_EQ(shown(history), (Ids{6} + range(0, 6) + range(7, 11)));
}

TEST(MessageHistory, theOthersStayWhenARowGoesWhileTheStoreCannotBeRead) {
    Timeline timeline(10);
    MessageHistory history = timeline.opened();
    timeline.insert({20, 21}, 4);
    timeline.tell(21, history);
    timeline.take(20);
    timeline.fails = true;
    EXPECT_TRUE(history.remove("20", timeline.read()));
    EXPECT_EQ(shown(history), range(3, 10));
    EXPECT_TRUE(history.failure());
    timeline.fails = false;
    timeline.moveWindow(history);
    EXPECT_EQ(shown(history), (Ids{3, 4, 21} + range(5, 10)));
    EXPECT_FALSE(history.failure());
}

// The store changes in every way, and what tells of it comes late: each row in its order, and the
// window in its own. No row is ever there twice, and once all is told the chat shows the store's
// newest rows with none missing.
void whateverChanges(bool canFail) {
    for (unsigned seed = 0; seed < 2000; ++seed) {
        SeededGenerator random{seed};
        const auto below = [&](std::size_t end) { return random.below(end); };
        Timeline timeline(static_cast<int>(below(13)));
        MessageHistory history;
        std::deque<int> changes;
        std::deque<Timeline::Newest> windows{timeline.newest()};
        Timeline::Newest window = timeline.newest();
        int next = 100;
        const auto tellOne = [&] {
            if (!windows.empty() && (changes.empty() || random.flip())) {
                window = windows.front();
                windows.pop_front();
                timeline.moveWindow(history, window);
            } else if (!changes.empty()) {
                const int id = changes.front();
                changes.pop_front();
                const bool isGone = std::ranges::count(timeline.ids, id) == 0;
                // Marmot may have told of it before it went.
                if (!isGone || canFail) timeline.tell(id, history);
                if (isGone) history.remove(std::to_string(id), timeline.read());
            }
        };
        for (int i = 0; i < 40; ++i) {
            if (canFail) {
                timeline.failsFrom.reset();
                if (below(3) == 0)
                    timeline.failsFrom = timeline.reads + 1 + static_cast<int>(below(5));
            }
            const std::size_t place = below(timeline.ids.size() + 1);
            const std::size_t kind = below(10);
            if (kind < 3) {
                timeline.insertAt({next}, kind < 2 ? timeline.ids.size() : place);
                changes.push_back(next++);
            } else if (kind < 6) {
                if (timeline.ids.empty()) continue;
                const int id = timeline.ids[below(timeline.ids.size())];
                timeline.take(id);
                if (kind < 5) timeline.insertAt({id}, std::min(place, timeline.ids.size()));
                changes.push_back(id);
            } else if (kind == 6) {
                try {
                    history.loadOlder(timeline.read());
                } catch (const Error&) {
                    // The store failed, or the window begins with a row that is gone.
                }
            } else {
                tellOne();
            }
            if (random.flip()) windows.push_back(timeline.newest());
            const Ids now = shown(history);
            ASSERT_EQ(std::set<int>(now.begin(), now.end()).size(), now.size()) << "seed " << seed;
        }
        timeline.failsFrom.reset();
        windows.push_back(timeline.newest());
        while (!changes.empty() || !windows.empty()) tellOne();
        const Ids all = shown(history);
        ASSERT_LE(all.size(), timeline.ids.size()) << "seed " << seed;
        const auto count = static_cast<std::ptrdiff_t>(all.size());
        ASSERT_EQ(all, Ids(timeline.ids.end() - count, timeline.ids.end())) << "seed " << seed;
        ASSERT_GE(all.size(), window.ids.size()) << "seed " << seed;
        ASSERT_TRUE(history.hasOlder() || all.size() == timeline.ids.size()) << "seed " << seed;
    }
}

TEST(MessageHistory, whateverChangesInTheStoreTheChatShowsItInTheEnd) { whateverChanges(false); }

TEST(MessageHistory, whateverChangesWhileTheStoreFailsNowAndThenTheChatShowsItInTheEnd) {
    whateverChanges(true);
}

// A window that fills up

TEST(MessageHistory, theFirstMessagesStayWhenTheWindowThatHeldThemAllMovesOn) {
    Timeline timeline(4);
    MessageHistory history;
    timeline.moveWindow(history);
    EXPECT_FALSE(history.hasOlder());
    for (int id = 4; id < 9; ++id) {
        timeline.insert({id}, id - 1);
        timeline.moveWindow(history);
        EXPECT_EQ(shown(history), range(0, id + 1));
        EXPECT_FALSE(history.hasOlder());
    }
}

TEST(MessageHistory, aNewMessageAtTheEndCostsAReadOfOneRow) {
    Timeline timeline(500, 200, 200);
    MessageHistory history;
    timeline.moveWindow(history);
    for (int id = 500; id < 1000; ++id) {
        timeline.insert({id}, id - 1);
        const int reads = timeline.reads;
        const std::size_t rows = timeline.rowsRead;
        timeline.tell(id, history);
        timeline.moveWindow(history);
        // The first one finds nothing held yet, and reads a page.
        EXPECT_LE(timeline.reads - reads, id == 500 ? 2 : 1);
        EXPECT_LE(timeline.rowsRead - rows, id == 500 ? 201u : 1u);
    }
    EXPECT_EQ(shown(history), range(300, 1000));
}

TEST(MessageHistory, aChangeToAMessageOfTheWindowCostsTwoReadsOfOneRow) {
    Timeline timeline(500, 200, 200);
    MessageHistory history = timeline.opened();
    timeline.insert({500, 501}, 499);
    timeline.tell(500, history);
    timeline.tell(501, history);
    // As one that went out while the next was written.
    for (const int id : {499, 500, 501}) {
        const std::size_t rows = timeline.rowsRead;
        EXPECT_FALSE(timeline.tell(id, history));
        EXPECT_LE(timeline.rowsRead - rows, 2u) << id;
    }
}

TEST(MessageHistory, aWindowThatMovesOnByMoreThanAPageLeavesNoMessageOut) {
    Timeline timeline(4);
    MessageHistory history;
    timeline.moveWindow(history);
    timeline.insert(range(4, 10), 3);
    timeline.moveWindow(history);
    EXPECT_EQ(shown(history), range(0, 10));
    EXPECT_FALSE(history.hasOlder());
}

}  // namespace kannu
