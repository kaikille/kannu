#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "kannu/models.h"

namespace kannu {

// The rows of an open chat from before Marmot's window, which holds 200 at most. They are read page
// by page and always end where the window begins, also after it has moved on.
class MessageHistory {
public:
    struct Position {
        std::string id;
        std::uint64_t timelineAt = 0;

        bool operator==(const Position&) const = default;
    };

    struct Row {
        Position position;
        // Empty for a row the chat view does not draw, such as a voice room's event.
        std::optional<ChatMessage> message;

        bool operator==(const Row&) const = default;
    };
    using Rows = std::vector<Row>;

    struct Page {
        Rows rows;
        bool hasOlder = false;
    };

    // The rows next to a position, a page of them or the nearest one alone, or the chat's last row.
    struct Span {
        enum class Kind { before, after, last };

        Kind kind = Kind::last;
        Position position;
        bool isNearest = false;
    };
    // Throws an Error when the store cannot be read.
    using Read = std::function<Page(const Span&)>;

    // Whether the chat has rows older than the ones here and in the window.
    bool hasOlder() const { return hasOlder_; }
    // Why some of the rows between the first one here and the window may be missing.
    const std::optional<Error>& failure() const { return failure_; }
    // The rows from before the window.
    Rows older() const;
    // Every row held, the window's too. An own message a relay took late leaves the window's end
    // for its place among the older rows, and the window may say so later.
    Rows all() const;

    // Keeps the rows that new messages push out of the window. When the store cannot be read they
    // stay as the window had them, and the next call reads them.
    void windowMoved(Rows newest, bool windowHasOlder, const Read& read);
    // Reads one page further back and answers how many of its rows the chat view draws, or nothing
    // when there is nothing older.
    std::optional<int> loadOlder(const Read& read);
    // Takes over a row that is new in the store or has changed there, and answers whether that
    // changed the older ones. Marmot orders rows by the group's epoch and the time in the message,
    // so one that comes late can stand among them, and one can move. Only the store knows where,
    // and it may be ahead of what it has told so far, so all are read again then.
    bool update(const Row& row, const Read& read);
    // Drops a row that is gone from the store, and answers whether that changed the older ones.
    bool remove(const std::string& id, const Read& read);

private:
    void join(const Rows& left, const Read& read);
    Rows rowsUntil(const Position& start, const Rows& gone, const Read& read);
    bool place(const Row& row, const Read& read);
    bool isUnsure(const Position& position, const Read& read);
    void readAgain(const std::optional<Position>& last, const Read& read);
    void loosen(const Error& error);
    void keepAhead(const Row& row, const std::optional<std::string>& older, const Position& last);
    std::optional<Rows> span(const Row& first, const Position& last, const Read& read) const;

    bool hasOlder_ = false;
    std::optional<Error> failure_;
    Rows rows_;
    // The rows from the window's first one on, as the store had them, so that the window can move
    // on with no read. Empty once a change made their order unsure.
    Rows ahead_;
    // Rows shown after the others while the store cannot be read, as they were when it last could.
    Rows loose_;
    // Whether nothing is missing between rows_ and the window, as far as the store has told.
    bool isJoined_ = true;
    // Rows that others were placed by before the store told where these stand, by id. One can have
    // moved, so all are read again once the store tells of it. Where the only row it placed is none
    // of the older ones, that one's id is here, and nothing is read while it still comes next.
    std::map<std::string, std::optional<std::string>> unsure_;
    // The window as Marmot last gave it.
    Rows window_;
};

}  // namespace kannu
