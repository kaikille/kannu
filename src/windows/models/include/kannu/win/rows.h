#pragma once

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "kannu/win/view_model.h"

namespace kannu::win {

// How a list of rows changed, so a list on screen keeps its place when a message arrives.
struct RowChange {
    // Every row was replaced: the order changed, or rows went away that were not the first.
    bool reset = false;
    // Rows replaced where they stand, counted without those that went.
    std::vector<std::size_t> changed;
    // Rows added at the end.
    std::size_t appended = 0;
    // Rows gone from the beginning, as the oldest of a chat that holds no more of them.
    std::size_t dropped = 0;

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

// Rows with an id each. An update that only appends or changes rows, or drops the first ones, keeps
// the rest.
template <typename Row, auto Key>
class Rows {
public:
    const std::vector<Row>& rows() const { return rows_; }
    std::size_t size() const { return rows_.size(); }

    void replace(std::vector<Row> next) {
        RowChange change;
        const auto first = next.empty() ? rows_.end()
                                        : std::ranges::find(rows_, next.front().*Key, Key);
        const auto dropped = static_cast<std::size_t>(first - rows_.begin());
        const std::size_t kept = rows_.size() - dropped;
        bool keepsOrder = next.size() >= kept && (kept > 0 || rows_.empty());
        for (std::size_t i = 0; keepsOrder && i < kept; ++i)
            keepsOrder = rows_[dropped + i].*Key == next[i].*Key;
        if (!keepsOrder) {
            change.reset = true;
        } else {
            for (std::size_t i = 0; i < kept; ++i)
                if (rows_[dropped + i] != next[i]) change.changed.push_back(i);
            change.appended = next.size() - kept;
            change.dropped = dropped;
        }
        rows_ = std::move(next);
        if (change != RowChange{}) changed(change);
    }

    Signal<const RowChange&> changed;

private:
    std::vector<Row> rows_;
};

using ChatRows = Rows<Chat, &Chat::id>;
using MessageRows = Rows<ChatMessage, &ChatMessage::id>;
using MemberRows = Rows<Member, &Member::id>;

}  // namespace kannu::win
