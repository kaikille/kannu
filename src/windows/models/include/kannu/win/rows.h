#pragma once

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "kannu/win/view_model.h"

namespace kannu::win {

// How a list of rows changed, so a list on screen keeps its place when a message arrives.
struct RowChange {
    // Every row was replaced: the order changed or rows went away.
    bool reset = false;
    // Rows replaced where they stood.
    std::vector<std::size_t> changed;
    // Rows added at the end.
    std::size_t appended = 0;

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

// Rows with an id each. An update that only appends or changes rows keeps the rest.
template <typename Row, auto Key>
class Rows {
public:
    const std::vector<Row>& rows() const { return rows_; }
    std::size_t size() const { return rows_.size(); }

    void replace(std::vector<Row> next) {
        RowChange change;
        const std::size_t before = rows_.size();
        bool keepsOrder = next.size() >= before;
        for (std::size_t i = 0; keepsOrder && i < before; ++i)
            keepsOrder = rows_[i].*Key == next[i].*Key;
        if (!keepsOrder) {
            change.reset = true;
            rows_ = std::move(next);
        } else {
            for (std::size_t i = 0; i < before; ++i) {
                if (rows_[i] == next[i]) continue;
                rows_[i] = next[i];
                change.changed.push_back(i);
            }
            change.appended = next.size() - before;
            rows_.insert(rows_.end(), std::make_move_iterator(next.begin() + before),
                         std::make_move_iterator(next.end()));
        }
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
