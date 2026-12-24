/// The rows of an open chat from before MarmotKit's window, which holds 200 at most. They are
/// read page by page and always end where the window begins, also after it has moved on.
struct MessageHistory {
    struct Position: Equatable {
        var id: String
        var timelineAt: UInt64
    }

    struct Row: Equatable {
        var position: Position
        /// Nil for a row the chat view does not draw, such as a voice room's event.
        var message: ChatMessage?
        /// Whether MarmotKit counts the row as unread and takes the read marker on it.
        var isCounted = false
    }

    struct Page {
        var rows: [Row]
        var hasOlder: Bool
    }

    /// The rows next to a position, a page of them or the nearest one alone, or the chat's last row.
    enum Span {
        case before(Position, nearest: Bool = false)
        case after(Position, nearest: Bool = false)
        case last
    }

    private struct WindowIsBehind: Error {}

    /// Whether the chat has rows older than the ones here and in the window.
    private(set) var hasOlder = false
    /// Why some of the rows between the first one here and the window may be missing.
    private(set) var failure: Error?
    private var rows: [Row] = []
    /// The rows from the window's first one on, as the store had them, so that the window can move
    /// on with no read. Empty once a change made their order unsure.
    private var ahead: [Row] = []
    /// Rows shown after the others while the store cannot be read, as they were when it last could.
    private var loose: [Row] = []
    /// Whether nothing is missing between `rows` and the window, as far as the store has told.
    private var isJoined = true
    /// Rows that others were placed by before the store told where these stand, by id. One can have
    /// moved, so the older rows are all read again once the store tells of it. Where the only row
    /// it placed is none of the older ones, that one's id is here, and the older rows are read
    /// again only when it no longer comes next.
    private var unsure: [String: String?] = [:]
    /// The window as MarmotKit last gave it.
    private var window: [Row] = []

    private var windowStart: Position? { window.first?.position }

    /// The rows from before the window.
    var older: [Row] { rows + loose }

    /// Every row held, the window's too. An own message a relay took late leaves the window's end
    /// for its place among the older rows, and the window may say so later.
    var all: [Row] {
        var all = older
        all.removeAll(among: window)
        return all + window
    }

    /// Keeps the rows that new messages push out of the window. When the store cannot be read they
    /// stay as the window had them, and the next call reads them.
    mutating func windowMoved(to newest: [Row], hasOlder windowHasOlder: Bool, read: (Span) throws -> Page) {
        let left = window
        window = newest
        defer {
            if !zip(ahead, window).allSatisfy({ $0.position.id == $1.position.id }) { ahead = [] }
            if rows.isEmpty { (ahead, unsure, hasOlder) = ([], [:], windowHasOlder) }
        }
        guard windowHasOlder, let start = windowStart, !left.isEmpty else {
            (rows, loose, isJoined, failure) = ([], [], true, nil)
            return
        }
        var gone = left
        gone.removeAll(among: window)
        guard !isJoined || !gone.isEmpty else { return }
        do {
            let known = try rowsUntil(start, orFrom: loose + gone, read: read)
            let index = known.index(of: start) ?? 0
            (rows, ahead) = (Array(known[..<index]), Array(known[index...]))
            (loose, isJoined, failure) = ([], true, nil)
        } catch {
            loose.removeAll(among: left)
            loose += left
            loose.removeAll(among: rows)
            (ahead, isJoined, failure) = ([], false, error is WindowIsBehind ? nil : error)
        }
    }

    /// The rows held and the ones after them until the window, and some of its own.
    private mutating func rowsUntil(
        _ start: Position, orFrom gone: [Row], read: (Span) throws -> Page
    ) throws -> [Row] {
        let known = rows + ahead
        if isJoined, known.index(of: start) != nil { return known }
        // A row can have moved past the window's first one, or be gone.
        for end in rows.indices.reversed() {
            guard let next = try path(from: rows[end].position, to: start, read: read) else { continue }
            unsure.updateValue(nil, forKey: rows[end].position.id)
            var joined = Array(rows[...end])
            joined.removeAll(among: next)
            return joined + next
        }
        for row in gone {
            guard let next = try path(from: row.position, to: start, read: read) else { continue }
            let page = try read(.before(next[0].position, nearest: true))
            hasOlder = page.hasOlder
            return page.rows + next
        }
        var held = rows + gone
        held.removeAll(among: window)
        if held.contains(where: { !isGone($0.position, read: read) }) { throw WindowIsBehind() }
        return []
    }

    /// The rows after a position, page by page until the window's first one is among them, or nil
    /// when that one does not come after it.
    private func path(from position: Position, to start: Position, read: (Span) throws -> Page) throws -> [Row]? {
        var path: [Row] = []
        var last = position
        while true {
            do {
                let page = try read(.after(last)).rows
                path.removeAll(among: page)
                path += page
            } catch {
                if isGone(last, read: read) { return nil }
                throw error
            }
            if path.index(of: start) != nil { return path }
            guard let next = path.last?.position, next != last else {
                if isGone(start, read: read) { throw WindowIsBehind() }
                return nil
            }
            last = next
        }
    }

    /// MarmotKit refuses a position whose row is gone, with no error of its own for that. A store
    /// that gives its last row, which takes no position, can be read.
    private func isGone(_ position: Position, read: (Span) throws -> Page) -> Bool {
        (try? read(.after(position, nearest: true))) == nil && (try? read(.last)) != nil
    }

    /// Reads one page further back and answers how many of its rows the chat view draws, or nil
    /// when there is nothing older.
    mutating func loadOlder(read: (Span) throws -> Page) throws -> Int? {
        while hasOlder, let start = older.first?.position ?? windowStart {
            let page: Page
            do {
                page = try read(.before(start))
            } catch {
                guard !older.isEmpty, isGone(start, read: read) else { throw error }
                _ = remove(start.id, read: read)
                continue
            }
            unsure.updateValue(nil, forKey: start.id)
            for list in [\MessageHistory.rows, \.ahead, \.loose] {
                self[keyPath: list].removeAll(among: page.rows)
            }
            rows.insert(contentsOf: page.rows, at: 0)
            hasOlder = page.hasOlder && !page.rows.isEmpty
            return page.rows.count { $0.message != nil }
        }
        return nil
    }

    /// Takes over a row that is new in the store or has changed there, and answers whether that
    /// changed the older ones. MarmotKit orders rows by the group's epoch and the time in the
    /// message, so one that comes late can stand among them, and one can move. Only the store
    /// knows where, and it may be ahead of what it has told so far, so all are read again then.
    mutating func update(_ row: Row, read: (Span) throws -> Page) -> Bool {
        window.replace(row)
        loose.replace(row)
        let isLoose = loose.index(of: row.position) != nil
        guard let last = rows.last else { return isLoose }
        do {
            return try place(row, last: last, read: read) || isLoose
        } catch {
            // The store tells next that it is gone.
            if isGone(row.position, read: read) { return isLoose }
            loosen(error)
            return true
        }
    }

    /// Puts the row where the store has it, and answers whether that changed `rows` or `hasOlder`.
    private mutating func place(_ row: Row, last: Row, read: (Span) throws -> Page) throws -> Bool {
        let id = row.position.id
        let held = rows.index(ofID: id)
        rows.replace(row)
        let before = try read(.before(row.position, nearest: true)).rows.first?.position.id
        let isFirst = before == nil && !hasOlder
        if try isUnsure(row.position, read: read) {
            // Its neighbours do not show what else has moved.
        } else if let held, held > 0 {
            if rows[held - 1].position.id == before { return true }
        } else if held != nil {
            if hasOlder || isFirst {
                // It may have moved back, past rows that are not here.
                let next = rows.count > 1 ? rows[1].position : windowStart
                let after = try read(.after(row.position, nearest: true)).rows.first?.position.id
                if after == next?.id { return true }
            }
        } else {
            keepAhead(row, after: before, last: last)
            if id == windowStart?.id {
                if before == last.position.id { return false }
            } else if !isFirst, rows.index(ofID: before) == nil {
                if let before {
                    unsure.updateValue(unsure[before, default: id] == id ? id : nil, forKey: before)
                }
                return false
            }
        }
        let (shown, hadOlder) = (older, hasOlder)
        if isFirst {
            rows.removeAll(among: [row])
            rows.insert(row, at: 0)
        }
        try readAgain(last: last, read: read)
        return held != nil || hasOlder != hadOlder || older != shown
    }

    /// Whether more than the row itself may have moved since others were placed by it.
    private mutating func isUnsure(_ position: Position, read: (Span) throws -> Page) throws -> Bool {
        guard let placed = unsure[position.id] else { return false }
        guard let placed, try read(.after(position, nearest: true)).rows.first?.position.id == placed else {
            return true
        }
        unsure[position.id] = nil
        return false
    }

    /// Reads the rows here again, `last` and what the store has before the window among them.
    private mutating func readAgain(last: Row?, read: (Span) throws -> Page) throws {
        while let last, let first = rows.first {
            if let span = try span(from: first, past: last, read: read) {
                rows = span
                break
            }
            rows.removeFirst()
        }
        (ahead, unsure) = ([], [:])
        loose.removeAll(among: rows)
        hasOlder = try rows.first.map { try !read(.before($0.position, nearest: true)).rows.isEmpty } ?? true
    }

    /// Keeps the rows as they are until the window's next change reads them.
    private mutating func loosen(_ error: Error) {
        loose.removeAll(among: rows)
        (rows, ahead, loose, isJoined, failure) = ([], [], older, false, error)
    }

    /// Takes over a row that changed in its place or came after the last one. Any other change is
    /// left to the next read.
    private mutating func keepAhead(_ row: Row, after older: String?, last: Row) {
        let index = ahead.index(of: row.position)
        if let index, older == (index > 0 ? ahead[index - 1] : last).position.id {
            ahead[index] = row
        } else if index == nil, !ahead.isEmpty, older == ahead.last?.position.id {
            ahead.append(row)
        } else {
            ahead = []
        }
    }

    /// The rows from the first one here to the window, as the store has them now, or nil when the
    /// store has the first one no longer. The window may not have said yet that it begins after `last`.
    private func span(from first: Row, past last: Row, read: (Span) throws -> Page) throws -> [Row]? {
        var span = [first]
        while true {
            let page: Page
            do {
                page = try read(.after(span[span.count - 1].position))
            } catch {
                if isGone(first.position, read: read) { return nil }
                throw error
            }
            span += page.rows
            let start = span.firstIndex { $0.position.id == windowStart?.id }
            let end = span.firstIndex { $0.position.id == last.position.id }
            if page.rows.isEmpty || (start != nil && end != nil) {
                return Array(span[..<max(start ?? 0, end.map { $0 + 1 } ?? 0)])
            }
        }
    }

    /// Drops a row that is gone from the store, and answers whether that changed the older ones.
    mutating func remove(_ id: String, read: (Span) throws -> Page) -> Bool {
        let count = older.count
        let wasOnly = rows.count == 1 && rows[0].position.id == id
        for list in [\MessageHistory.rows, \.ahead, \.loose] {
            self[keyPath: list].removeAll { $0.position.id == id }
        }
        guard unsure.removeValue(forKey: id) != nil || wasOnly else { return older.count < count }
        do {
            try readAgain(last: rows.last, read: read)
        } catch {
            loosen(error)
        }
        return true
    }
}

private extension [MessageHistory.Row] {
    func index(of position: MessageHistory.Position) -> Int? { index(ofID: position.id) }

    func index(ofID id: String?) -> Int? { firstIndex { $0.position.id == id } }

    mutating func replace(_ row: Element) {
        if let index = index(of: row.position) { self[index] = row }
    }

    /// Drops the rows that stand among the others too.
    mutating func removeAll(among others: [Element]) {
        let ids = Set(others.map(\.position.id))
        removeAll { ids.contains($0.position.id) }
    }
}
