#include "message_history.h"

#include <algorithm>
#include <iterator>
#include <set>
#include <utility>

namespace kannu {

namespace {

using Page = MessageHistory::Page;
using Position = MessageHistory::Position;
using Read = MessageHistory::Read;
using Row = MessageHistory::Row;
using Rows = MessageHistory::Rows;
using Span = MessageHistory::Span;

struct WindowIsBehind {};

Span before(const Position& position, bool isNearest = false) {
    return {Span::Kind::before, position, isNearest};
}

Span after(const Position& position, bool isNearest = false) {
    return {Span::Kind::after, position, isNearest};
}

std::optional<std::size_t> indexOf(const Rows& rows, const std::string& id) {
    const auto found = std::ranges::find_if(
        rows, [&](const Row& row) { return row.position.id == id; });
    if (found == rows.end()) return std::nullopt;
    return static_cast<std::size_t>(found - rows.begin());
}

void replace(Rows& rows, const Row& row) {
    if (const auto index = indexOf(rows, row.position.id)) rows[*index] = row;
}

// Drops the rows that stand among the others too.
void removeAll(Rows& rows, const Rows& others) {
    std::set<std::string> ids;
    for (const Row& other : others) ids.insert(other.position.id);
    std::erase_if(rows, [&](const Row& row) { return ids.contains(row.position.id); });
}

void append(Rows& rows, const Rows& others) {
    rows.insert(rows.end(), others.begin(), others.end());
}

const Position* first(const Rows& rows) {
    return rows.empty() ? nullptr : &rows.front().position;
}

std::optional<std::string> idOf(const Position* position) {
    if (!position) return std::nullopt;
    return position->id;
}

// Marmot refuses a position whose row is gone, with no error of its own for that. A store that
// gives its last row, which takes no position, can be read.
bool isGone(const Position& position, const Read& read) {
    const auto canRead = [&](const Span& span) {
        try {
            read(span);
            return true;
        } catch (const Error&) {
            return false;
        }
    };
    return !canRead(after(position, true)) && canRead({});
}

// The rows after a position, page by page until the window's first one is among them, or nothing
// when that one does not come after it.
std::optional<Rows> path(const Position& from, const Position& start, const Read& read) {
    Rows path;
    Position last = from;
    while (true) {
        try {
            const Rows page = read(after(last)).rows;
            removeAll(path, page);
            append(path, page);
        } catch (const Error&) {
            if (isGone(last, read)) return std::nullopt;
            throw;
        }
        if (indexOf(path, start.id)) return path;
        if (path.empty() || path.back().position == last) {
            if (isGone(start, read)) throw WindowIsBehind();
            return std::nullopt;
        }
        last = path.back().position;
    }
}

}  // namespace

Rows MessageHistory::older() const {
    Rows older = rows_;
    append(older, loose_);
    return older;
}

Rows MessageHistory::all() const {
    Rows all = older();
    removeAll(all, window_);
    append(all, window_);
    return all;
}

void MessageHistory::windowMoved(Rows newest, bool windowHasOlder, const Read& read) {
    const Rows left = std::exchange(window_, std::move(newest));
    if (windowHasOlder && !window_.empty() && !left.empty()) {
        join(left, read);
    } else {
        rows_.clear();
        loose_.clear();
        isJoined_ = true;
        failure_.reset();
    }
    const std::size_t shared = std::min(ahead_.size(), window_.size());
    for (std::size_t i = 0; i < shared; ++i) {
        if (ahead_[i].position.id == window_[i].position.id) continue;
        ahead_.clear();
        break;
    }
    if (rows_.empty()) {
        ahead_.clear();
        unsure_.clear();
        hasOlder_ = windowHasOlder;
    }
}

void MessageHistory::join(const Rows& left, const Read& read) {
    Rows gone = left;
    removeAll(gone, window_);
    if (isJoined_ && gone.empty()) return;
    const auto keep = [&](const std::optional<Error>& failure) {
        removeAll(loose_, left);
        append(loose_, left);
        removeAll(loose_, rows_);
        ahead_.clear();
        isJoined_ = false;
        failure_ = failure;
    };
    try {
        const Position& start = window_.front().position;
        Rows candidates = loose_;
        append(candidates, gone);
        Rows known = rowsUntil(start, candidates, read);
        const auto split = known.begin() + static_cast<std::ptrdiff_t>(
                                               indexOf(known, start.id).value_or(0));
        ahead_.assign(split, known.end());
        known.erase(split, known.end());
        rows_ = std::move(known);
        loose_.clear();
        isJoined_ = true;
        failure_.reset();
    } catch (const WindowIsBehind&) {
        keep(std::nullopt);
    } catch (const Error& error) {
        keep(error);
    }
}

// The rows held and the ones after them until the window, and some of its own.
Rows MessageHistory::rowsUntil(const Position& start, const Rows& gone, const Read& read) {
    if (isJoined_) {
        Rows known = rows_;
        append(known, ahead_);
        if (indexOf(known, start.id)) return known;
    }
    // A row can have moved past the window's first one, or be gone.
    for (std::size_t count = rows_.size(); count > 0; --count) {
        const auto next = path(rows_[count - 1].position, start, read);
        if (!next) continue;
        unsure_[rows_[count - 1].position.id] = std::nullopt;
        Rows joined(rows_.begin(), rows_.begin() + static_cast<std::ptrdiff_t>(count));
        removeAll(joined, *next);
        append(joined, *next);
        return joined;
    }
    for (const Row& row : gone) {
        const auto next = path(row.position, start, read);
        if (!next) continue;
        Page page = read(before(next->front().position, true));
        hasOlder_ = page.hasOlder;
        append(page.rows, *next);
        return std::move(page.rows);
    }
    Rows held = rows_;
    append(held, gone);
    removeAll(held, window_);
    if (std::ranges::any_of(held, [&](const Row& row) { return !isGone(row.position, read); }))
        throw WindowIsBehind();
    return {};
}

std::optional<int> MessageHistory::loadOlder(const Read& read) {
    while (hasOlder_) {
        const bool holdsOlder = !rows_.empty() || !loose_.empty();
        const Position* oldest = first(!rows_.empty() ? rows_ : !loose_.empty() ? loose_ : window_);
        if (!oldest) return std::nullopt;
        const Position start = *oldest;
        Page page;
        try {
            page = read(before(start));
        } catch (const Error&) {
            if (!holdsOlder || !isGone(start, read)) throw;
            remove(start.id, read);
            continue;
        }
        unsure_[start.id] = std::nullopt;
        const auto drawn = std::ranges::count_if(
            page.rows, [](const Row& row) { return row.message.has_value(); });
        hasOlder_ = page.hasOlder && !page.rows.empty();
        for (Rows* list : {&rows_, &ahead_, &loose_}) removeAll(*list, page.rows);
        rows_.insert(rows_.begin(), std::make_move_iterator(page.rows.begin()),
                     std::make_move_iterator(page.rows.end()));
        return static_cast<int>(drawn);
    }
    return std::nullopt;
}

bool MessageHistory::update(const Row& row, const Read& read) {
    replace(window_, row);
    replace(loose_, row);
    const bool isLoose = indexOf(loose_, row.position.id).has_value();
    if (rows_.empty()) return isLoose;
    try {
        return place(row, read) || isLoose;
    } catch (const Error& error) {
        // The store tells next that it is gone.
        if (isGone(row.position, read)) return isLoose;
        loosen(error);
        return true;
    }
}

bool MessageHistory::place(const Row& row, const Read& read) {
    const std::string& id = row.position.id;
    const Position last = rows_.back().position;
    const auto held = indexOf(rows_, id);
    replace(rows_, row);
    const auto older = idOf(first(read(before(row.position, true)).rows));
    const bool isFirst = !older && !hasOlder_;
    if (isUnsure(row.position, read)) {
        // Its neighbours do not show what else has moved.
    } else if (held && *held > 0) {
        if (rows_[*held - 1].position.id == older) return true;
    } else if (held) {
        // It may have moved back, past rows that are not here.
        const auto next = idOf(rows_.size() > 1 ? &rows_[1].position : first(window_));
        if ((hasOlder_ || isFirst) &&
            idOf(first(read(after(row.position, true)).rows)) == next)
            return true;
    } else {
        keepAhead(row, older, last);
        if (id == idOf(first(window_))) {
            if (older == last.id) return false;
        } else if (!isFirst && !(older && indexOf(rows_, *older))) {
            if (older) {
                const auto [placed, isNew] = unsure_.try_emplace(*older, id);
                if (!isNew && placed->second != id) placed->second.reset();
            }
            return false;
        }
    }
    const Rows shown = this->older();
    const bool hadOlder = hasOlder_;
    if (isFirst) {
        removeAll(rows_, {row});
        rows_.insert(rows_.begin(), row);
    }
    readAgain(last, read);
    return held || hasOlder_ != hadOlder || this->older() != shown;
}

bool MessageHistory::isUnsure(const Position& position, const Read& read) {
    const auto placed = unsure_.find(position.id);
    if (placed == unsure_.end()) return false;
    if (!placed->second || placed->second != idOf(first(read(after(position, true)).rows)))
        return true;
    unsure_.erase(placed);
    return false;
}

// Reads the rows here again, the last one and what the store has before the window among them.
void MessageHistory::readAgain(const std::optional<Position>& last, const Read& read) {
    while (last && !rows_.empty()) {
        if (auto stored = span(rows_.front(), *last, read)) {
            rows_ = std::move(*stored);
            break;
        }
        rows_.erase(rows_.begin());
    }
    ahead_.clear();
    unsure_.clear();
    removeAll(loose_, rows_);
    hasOlder_ = rows_.empty() || !read(before(rows_.front().position, true)).rows.empty();
}

void MessageHistory::loosen(const Error& error) {
    removeAll(loose_, rows_);
    loose_ = older();
    rows_.clear();
    ahead_.clear();
    isJoined_ = false;
    failure_ = error;
}

// Takes over a row that changed in its place or came after the last one. Any other change is left
// to the next read.
void MessageHistory::keepAhead(const Row& row, const std::optional<std::string>& older,
                               const Position& last) {
    const auto index = indexOf(ahead_, row.position.id);
    if (index && older == (*index > 0 ? ahead_[*index - 1].position : last).id) {
        ahead_[*index] = row;
    } else if (!index && !ahead_.empty() && older == ahead_.back().position.id) {
        ahead_.push_back(row);
    } else {
        ahead_.clear();
    }
}

// The rows from the first one here to the window, as the store has them now, or nothing when the
// store has the first one no longer. The window may not have said yet that it begins after last.
std::optional<Rows> MessageHistory::span(const Row& first, const Position& last,
                                         const Read& read) const {
    Rows span{first};
    while (true) {
        Rows page;
        try {
            page = read(after(span.back().position)).rows;
        } catch (const Error&) {
            if (isGone(first.position, read)) return std::nullopt;
            throw;
        }
        append(span, page);
        const auto start =
            window_.empty() ? std::nullopt : indexOf(span, window_.front().position.id);
        const auto end = indexOf(span, last.id);
        if (page.empty() || (start && end)) {
            span.resize(std::max(start.value_or(0), end ? *end + 1 : 0));
            return span;
        }
    }
}

bool MessageHistory::remove(const std::string& id, const Read& read) {
    const bool wasOlder = indexOf(rows_, id) || indexOf(loose_, id);
    const bool wasLast = rows_.size() == 1 && rows_.front().position.id == id;
    for (Rows* list : {&rows_, &ahead_, &loose_})
        std::erase_if(*list, [&](const Row& row) { return row.position.id == id; });
    if (unsure_.erase(id) == 0 && !wasLast) return wasOlder;
    try {
        readAgain(rows_.empty() ? std::nullopt : std::optional(rows_.back().position), read);
    } catch (const Error& error) {
        loosen(error);
    }
    return true;
}

}  // namespace kannu
