#pragma once

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "kannu/message_text.h"
#include "kannu/win/view_model.h"

namespace kannu::win {

// How a list of rows changed, so a list on screen keeps its place when a message arrives.
struct RowChange {
    // Every row was replaced: the order changed, or rows went away that were not the first.
    bool reset = false;
    // Rows replaced where they stand, counted without those that went and with those put in front.
    std::vector<std::size_t> changed;
    // Rows added at the end.
    std::size_t appended = 0;
    // Rows gone from the beginning, as the oldest of a chat that holds no more of them.
    std::size_t dropped = 0;
    // Rows put in front of the first, as a chat's older messages.
    std::size_t prepended = 0;

    bool operator==(const RowChange&) const = default;
};

// Puts a row in at a place of a list on screen or, without an id, takes the one there out.
struct RowStep {
    std::size_t index = 0;
    std::optional<std::string> id;

    bool operator==(const RowStep&) const = default;
};

// The steps from the ids a list shows to the wanted ones. The row that is kept is never taken out
// while it is wanted, since the keyboard's focus goes with it: the others move around it.
inline std::vector<RowStep> rowSteps(std::vector<std::string> shown,
                                     const std::vector<std::string>& wanted,
                                     const std::string& kept) {
    std::vector<RowStep> steps;
    const auto takeOut = [&](std::size_t index) {
        steps.push_back({index, std::nullopt});
        shown.erase(shown.begin() + static_cast<std::ptrdiff_t>(index));
    };
    for (std::size_t i = shown.size(); i-- > 0;)
        if (std::ranges::find(wanted, shown[i]) == wanted.end()) takeOut(i);
    for (std::size_t i = 0; i < wanted.size(); ++i) {
        const auto place = [&] {
            return static_cast<std::size_t>(std::ranges::find(shown, wanted[i]) - shown.begin());
        };
        if (wanted[i] == kept && place() < shown.size()) {
            while (place() > i) takeOut(i);
            continue;
        }
        if (place() == i && i < shown.size()) continue;
        if (place() < shown.size()) takeOut(place());
        steps.push_back({i, wanted[i]});
        shown.insert(shown.begin() + static_cast<std::ptrdiff_t>(i), wanted[i]);
    }
    return steps;
}

// Rows with an id each. An update that only appends or changes rows, and drops the first ones or
// puts others in front of them, keeps the rest.
template <typename Row, auto Key>
class Rows {
public:
    const std::vector<Row>& rows() const { return rows_; }
    std::size_t size() const { return rows_.size(); }

    void replace(std::vector<Row> next) {
        RowChange change;
        const auto placeOf = [](const std::vector<Row>& first, const std::vector<Row>& rows) {
            const auto found = first.empty() ? rows.end()
                                             : std::ranges::find(rows, first.front().*Key, Key);
            return static_cast<std::size_t>(found - rows.begin());
        };
        std::size_t dropped = placeOf(next, rows_);
        std::size_t prepended = placeOf(rows_, next);
        if (dropped == rows_.size() && prepended < next.size()) dropped = 0;
        else prepended = 0;
        const std::size_t kept = rows_.size() - dropped;
        bool keepsOrder = next.size() >= prepended + kept && (kept > 0 || rows_.empty());
        for (std::size_t i = 0; keepsOrder && i < kept; ++i)
            keepsOrder = rows_[dropped + i].*Key == next[prepended + i].*Key;
        if (!keepsOrder) {
            change.reset = true;
        } else {
            for (std::size_t i = 0; i < kept; ++i)
                if (rows_[dropped + i] != next[prepended + i])
                    change.changed.push_back(prepended + i);
            change.appended = next.size() - prepended - kept;
            change.dropped = dropped;
            change.prepended = prepended;
        }
        rows_ = std::move(next);
        if (change != RowChange{}) changed(change);
    }

    Signal<const RowChange&> changed;

private:
    std::vector<Row> rows_;
};

using ChatRows = Rows<Chat, &Chat::id>;
using MessageRows = Rows<MessageRow, &MessageRow::id>;
using MemberRows = Rows<Member, &Member::id>;

}  // namespace kannu::win
