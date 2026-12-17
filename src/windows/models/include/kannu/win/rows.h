#pragma once

#include <cstddef>
#include <iterator>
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
