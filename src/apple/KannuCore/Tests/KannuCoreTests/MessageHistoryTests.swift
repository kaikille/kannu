import Foundation
import Testing

@testable import KannuCore

/// A chat's stored rows and the window on the newest of them, as MarmotKit keeps them.
private final class Timeline {
    struct Gone: Error {}

    var ids: [Int]
    /// The rows a chat view draws. Every other one is a voice room's event.
    var texts: Set<Int>
    /// What an edit changed the text of a row to.
    var edits: [Int: String] = [:]
    let window: Int
    let page: Int
    private(set) var reads = 0
    private(set) var rowsRead = 0
    var fails = false
    /// The first read that fails, counted by `reads`.
    var failsFrom: Int?
    /// A row that is taken away right before a read, counted by `reads`.
    var goes: (id: Int, read: Int)?
    /// A page that holds a row from before this one cannot be read.
    var damagedBefore: Int?

    init(_ ids: Range<Int>, texts: Set<Int>? = nil, window: Int = 4, page: Int = 3) {
        self.ids = Array(ids)
        self.texts = texts ?? Set(ids)
        self.window = window
        self.page = page
    }

    private func position(_ id: Int) -> MessageHistory.Position {
        MessageHistory.Position(id: "\(id)", timelineAt: UInt64(id))
    }

    private func row(_ id: Int) -> MessageHistory.Row {
        let message = ChatMessage.test("\(id)", content: .text(edits[id] ?? "hello"))
        return MessageHistory.Row(position: position(id), message: texts.contains(id) ? message : nil)
    }

    func read(_ span: MessageHistory.Span) throws -> MessageHistory.Page {
        let page = try page(span)
        rowsRead += page.rows.count
        return page
    }

    private func page(_ span: MessageHistory.Span) throws -> MessageHistory.Page {
        reads += 1
        if let goes, reads == goes.read { remove(goes.id) }
        if fails || reads >= failsFrom ?? .max { throw Gone() }
        switch span {
        case .before(let position, let nearest):
            guard let index = ids.firstIndex(of: Int(position.id)!) else { throw Gone() }
            let rows = ids[..<index].suffix(nearest ? 1 : page)
            if let damagedBefore, rows.contains(where: { $0 < damagedBefore }) { throw Gone() }
            return MessageHistory.Page(rows: rows.map(row), hasOlder: rows.count < index)
        case .after(let position, let nearest):
            guard let index = ids.firstIndex(of: Int(position.id)!) else { throw Gone() }
            return MessageHistory.Page(rows: ids[(index + 1)...].prefix(nearest ? 1 : page).map(row), hasOlder: true)
        case .last:
            return MessageHistory.Page(rows: ids.suffix(1).map(row), hasOlder: ids.count > 1)
        }
    }

    /// Stores new rows right after another one, or before all when there is none.
    func insert(_ new: [Int], after other: Int?) {
        insert(new, at: other.map { ids.firstIndex(of: $0)! + 1 } ?? 0)
    }

    func insert(_ new: [Int], at index: Int) {
        ids.insert(contentsOf: new, at: index)
        texts.formUnion(new)
    }

    /// Gives the last row a place further back, as MarmotKit does with an own message a relay
    /// took late.
    func moveLast(after other: Int) {
        let last = ids.removeLast()
        insert([last], after: other)
    }

    /// Gives a row another place, before all when there is no other one.
    func place(_ id: Int, after other: Int?) {
        remove(id)
        insert([id], after: other)
    }

    func remove(_ id: Int) { ids.removeAll { $0 == id } }

    /// Tells the history that a row is new or has changed, also when it is gone by now.
    func tell(_ id: Int, to history: inout MessageHistory) -> Bool { history.update(row(id), read: read) }

    /// Tells the history that a row is gone.
    func tellGone(_ id: Int, to history: inout MessageHistory) -> Bool { history.remove("\(id)", read: read) }

    /// What MarmotKit's window holds now.
    var newest: (ids: [Int], hasOlder: Bool) { (ids.suffix(window), window < ids.count) }

    func move(_ history: inout MessageHistory) { move(&history, to: newest) }

    func move(_ history: inout MessageHistory, to newest: (ids: [Int], hasOlder: Bool)) {
        history.windowMoved(to: newest.ids.map(row), hasOlder: newest.hasOlder, read: read)
    }

    /// A history that holds one page of older rows beside the window.
    func opened() throws -> MessageHistory {
        var history = MessageHistory()
        move(&history)
        _ = try history.loadOlder(read: read)
        reads = 0
        return history
    }

    /// Every message the chat shows: the history's and then the window's.
    func shown(_ history: MessageHistory) -> [Int] {
        history.all.compactMap { $0.message.map { Int($0.id)! } }
    }
}

private extension MessageHistory {
    var messages: [ChatMessage] { older.compactMap(\.message) }
}

private struct SeededGenerator: RandomNumberGenerator {
    var state: UInt64

    mutating func next() -> UInt64 {
        state &+= 0x9E37_79B9_7F4A_7C15
        var mixed = state
        mixed = (mixed ^ (mixed >> 30)) &* 0xBF58_476D_1CE4_E5B9
        mixed = (mixed ^ (mixed >> 27)) &* 0x94D0_49BB_1331_11EB
        return mixed ^ (mixed >> 31)
    }
}

@Suite struct MessageHistoryTests {
    @Test func olderRowsAreReadPageByPageToTheFirst() throws {
        let timeline = Timeline(0..<10)
        var history = MessageHistory()
        timeline.move(&history)
        #expect(history.hasOlder)
        #expect(timeline.shown(history) == Array(6..<10))
        #expect(try history.loadOlder(read: timeline.read) == 3)
        #expect(timeline.shown(history) == Array(3..<10))
        #expect(try history.loadOlder(read: timeline.read) == 3)
        #expect(timeline.shown(history) == Array(0..<10))
        #expect(!history.hasOlder)
        #expect(try history.loadOlder(read: timeline.read) == nil)
        #expect(timeline.reads == 2)
    }

    @Test func aPageOfVoiceRoomEventsHoldsNoMessageButGoesOn() throws {
        let timeline = Timeline(0..<10, texts: [0, 1])
        var history = MessageHistory()
        timeline.move(&history)
        #expect(try history.loadOlder(read: timeline.read) == 0)
        #expect(history.hasOlder)
        #expect(try history.loadOlder(read: timeline.read) == 2)
        #expect(timeline.shown(history) == [0, 1])
    }

    @Test func rowsNewMessagesPushOutOfTheWindowStayInTheChat() throws {
        let timeline = Timeline(0..<10)
        var history = MessageHistory()
        timeline.move(&history)
        _ = try history.loadOlder(read: timeline.read)
        // More than a page and more than a window at once.
        timeline.ids += 10..<18
        timeline.texts.formUnion(10..<18)
        timeline.move(&history)
        #expect(timeline.shown(history) == Array(3..<18))
        #expect(history.hasOlder)
    }

    @Test func aWindowThatMovesBackRepeatsNoMessage() throws {
        let timeline = Timeline(0..<10)
        var history = MessageHistory()
        timeline.move(&history)
        _ = try history.loadOlder(read: timeline.read)
        // A failed message is discarded, and the window takes an older row in for it.
        timeline.ids.removeLast()
        timeline.move(&history)
        #expect(timeline.shown(history) == Array(3..<9))
    }

    @Test func aMessageTheWindowHoldsIsNotShownAmongTheOlderOnesToo() throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        timeline.move(&history, to: ([6, 7, 8, 9, 4], true))
        #expect(timeline.shown(history) == [3, 5, 6, 7, 8, 9, 4])
    }

    @Test func nothingIsReadWhileTheWindowStays() throws {
        let timeline = Timeline(0..<10)
        var history = MessageHistory()
        timeline.move(&history)
        timeline.move(&history)
        #expect(timeline.reads == 0)
        _ = try history.loadOlder(read: timeline.read)
        timeline.move(&history)
        #expect(timeline.reads == 1)
    }

    /// The rows the window held are what a person further up looks at.
    @Test(arguments: [1, 8]) func rowsStayWithNoOlderOnesHeldToo(count: Int) {
        let timeline = Timeline(0..<10)
        var history = MessageHistory()
        timeline.move(&history)
        timeline.insert(Array(10..<(10 + count)), after: 9)
        timeline.move(&history)
        #expect(timeline.shown(history) == Array(6..<(10 + count)))
        #expect(history.hasOlder)
    }

    @Test func aGapThatCannotBeReadKeepsTheRowsAndIsReadLater() throws {
        let timeline = Timeline(0..<10)
        var history = MessageHistory()
        timeline.move(&history)
        _ = try history.loadOlder(read: timeline.read)
        timeline.ids += 10..<18
        timeline.texts.formUnion(10..<18)
        timeline.fails = true
        timeline.move(&history)
        #expect(timeline.shown(history) == Array(3..<10) + Array(14..<18))
        #expect(history.failure is Timeline.Gone)
        timeline.insert([18], after: 17)
        timeline.move(&history)
        #expect(timeline.shown(history) == Array(3..<10) + Array(14..<19))
        timeline.fails = false
        timeline.move(&history)
        #expect(timeline.shown(history) == Array(3..<19))
        #expect(history.failure == nil)
        #expect(history.hasOlder)
    }

    @Test func aRowThatMovedToTheEndStaysUntilTheWindowHasIt() throws {
        let timeline = Timeline(0..<10)
        var history = MessageHistory()
        timeline.move(&history)
        timeline.ids = [0, 1, 2, 3, 4, 5, 7, 8, 9, 10, 6]
        timeline.texts.insert(10)
        timeline.move(&history, to: ([7, 8, 9, 10], hasOlder: true))
        #expect(timeline.shown(history) == [6, 7, 8, 9, 10])
        timeline.move(&history)
        #expect(timeline.shown(history).suffix(5) == [7, 8, 9, 10, 6])
    }

    @Test func aFirstRowThatIsGoneIsTheOnlyOneDropped() throws {
        let timeline = Timeline(0..<10)
        var history = MessageHistory()
        timeline.move(&history)
        _ = try history.loadOlder(read: timeline.read)
        timeline.ids.removeAll { $0 == 3 }
        #expect(try history.loadOlder(read: timeline.read) == 3)
        #expect(timeline.shown(history) == [0, 1, 2, 4, 5, 6, 7, 8, 9])
    }

    @Test func aPageThatCannotBeReadEndsTheReadingAndKeepsTheRows() throws {
        let timeline = Timeline(0..<20, texts: Set(0..<9))
        timeline.damagedBefore = 9
        var history = MessageHistory()
        timeline.move(&history)
        #expect(throws: Timeline.Gone.self) {
            while try history.loadOlder(read: timeline.read) != nil { try #require(timeline.reads < 50) }
        }
        #expect(history.older.map(\.position.id) == (10..<16).map(String.init))
        #expect(history.hasOlder)
    }

    @Test func aPageWithNoRowsEndsTheReading() throws {
        var history = MessageHistory()
        Timeline(0..<10).move(&history)
        #expect(try history.loadOlder { _ in .init(rows: [], hasOlder: true) } == 0)
        #expect(!history.hasOlder)
    }

    @Test func aFailureAtTheWindowItselfIsPassedOn() {
        let timeline = Timeline(0..<10)
        var history = MessageHistory()
        timeline.move(&history)
        timeline.fails = true
        #expect(throws: Timeline.Gone.self) { try history.loadOlder(read: timeline.read) }
        #expect(history.hasOlder)
    }

    @Test func aDiscardedMessageLeavesTheOlderRowsToo() throws {
        let timeline = Timeline(0..<10)
        var history = MessageHistory()
        timeline.move(&history)
        _ = try history.loadOlder(read: timeline.read)
        #expect(timeline.tellGone(4, to: &history))
        #expect(timeline.shown(history) == [3, 5, 6, 7, 8, 9])
    }

    // MARK: Rows that change in the store

    @Test func aMessageThatComesLateStandsAmongTheOlderOnes() throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        timeline.insert([40], after: 4)
        timeline.move(&history)
        #expect(timeline.tell(40, to: &history))
        #expect(timeline.shown(history) == [3, 4, 40, 5, 6, 7, 8, 9])
    }

    @Test func oneRightBeforeTheWindowIsShownToo() throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        timeline.insert([50], after: 5)
        #expect(timeline.tell(50, to: &history))
        #expect(timeline.shown(history) == [3, 4, 5, 50, 6, 7, 8, 9])
    }

    @Test(arguments: [[40, 41, 42], [42, 41, 40]])
    func severalThatComeLateTogetherAreAllShownOnce(told: [Int]) throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        timeline.insert([40, 41, 42], after: 4)
        for id in told { _ = timeline.tell(id, to: &history) }
        #expect(timeline.shown(history) == [3, 4, 40, 41, 42, 5, 6, 7, 8, 9])
    }

    @Test func anOwnMessageARelayTookLateMovesToItsPlace() throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        timeline.moveLast(after: 4)
        // MarmotKit's window has not said so yet, or says so first.
        var said = history
        #expect(timeline.tell(9, to: &history))
        timeline.move(&history)
        #expect(timeline.shown(history) == [3, 4, 9, 5, 6, 7, 8])
        timeline.move(&said)
        #expect(timeline.tell(9, to: &said))
        #expect(timeline.shown(said) == [3, 4, 9, 5, 6, 7, 8])
    }

    @Test func aRowThatMovesAmongTheOlderOnesStandsThereOnce() throws {
        for (id, other, shown) in [
            (5, 3, [3, 5, 4, 6, 7, 8, 9]), (4, 7, [3, 5, 6, 7, 4, 8, 9]),
        ] {
            let timeline = Timeline(0..<10)
            var history = try timeline.opened()
            timeline.ids.removeAll { $0 == id }
            timeline.insert([id], after: other)
            #expect(timeline.tell(id, to: &history))
            timeline.move(&history)
            #expect(timeline.shown(history) == shown)
        }
    }

    @Test(arguments: [3, 4, 5]) func aChangedMessageIsReplacedWhereItStands(id: Int) throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        timeline.edits[id] = "edited"
        #expect(timeline.tell(id, to: &history))
        #expect(timeline.shown(history) == Array(3..<10))
        #expect(history.messages.filter { $0.content == .text("edited") }.map(\.id) == ["\(id)"])
        // A look at the row before it, and after the first one too.
        #expect(timeline.reads == (id == 3 ? 2 : 1))
        // A store that cannot be read changes no place.
        timeline.edits[id] = "again"
        timeline.fails = true
        #expect(timeline.tell(id, to: &history))
        #expect(timeline.shown(history) == Array(3..<10))
        #expect(history.messages.filter { $0.content == .text("again") }.map(\.id) == ["\(id)"])
    }

    @Test func aRowOfTheWindowIsNoneOfTheOlderOnes() throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        for id in 6..<10 { #expect(!timeline.tell(id, to: &history)) }
        // A new message costs one look, and the window shows it.
        timeline.insert([10], after: 9)
        let reads = timeline.reads
        #expect(!timeline.tell(10, to: &history))
        #expect(timeline.reads == reads + 1)
        #expect(history.messages.map(\.id) == ["3", "4", "5"])
    }

    @Test func aMessageOlderThanAllIsReadWithTheNextPageOrIsTheFirst() throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        timeline.insert([90, 91], after: nil)
        #expect(!timeline.tell(90, to: &history))
        #expect(!timeline.tell(91, to: &history))
        #expect(try history.loadOlder(read: timeline.read) == 3)
        #expect(try history.loadOlder(read: timeline.read) == 2)
        #expect(!history.hasOlder)
        #expect(timeline.shown(history) == [90, 91] + Array(0..<10))
        timeline.insert([80, 81], after: nil)
        #expect(!timeline.tell(81, to: &history))
        #expect(timeline.tell(80, to: &history))
        #expect(timeline.shown(history) == [80, 81, 90, 91] + Array(0..<10))
    }

    @Test func aRowThatMovedAndWasNotToldOfYetIsShownOnce() throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        var older = history
        timeline.ids.removeAll { $0 == 4 }
        timeline.insert([4], after: 7)
        timeline.insert([10, 11, 12], after: 9)
        timeline.move(&history)
        #expect(timeline.shown(history) == [3, 5, 6, 7, 4, 8, 9, 10, 11, 12])

        timeline.ids = Array(0..<10)
        timeline.ids.removeAll { $0 == 5 }
        timeline.insert([5], after: 1)
        _ = try older.loadOlder(read: timeline.read)
        #expect(timeline.shown(older) == [1, 5, 2, 3, 4, 6, 7, 8, 9])
    }

    @Test func theOtherOlderRowsStayWhenTheFirstIsGone() throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        timeline.ids.removeAll { $0 == 3 }
        timeline.insert([40], after: 4)
        #expect(timeline.tell(40, to: &history))
        #expect(timeline.shown(history) == [4, 40, 5, 6, 7, 8, 9])
        #expect(history.hasOlder)
    }

    @Test func nothingIsReadForAChangeWhileNoOlderRowsAreHeld() {
        let timeline = Timeline(0..<10)
        var history = MessageHistory()
        timeline.move(&history)
        #expect(!timeline.tell(4, to: &history))
        #expect(!timeline.tellGone(4, to: &history))
        #expect(timeline.reads == 0)
    }

    @Test func theFirstRowOfTheWindowMovesAmongTheOlderOnes() throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        #expect(!timeline.tell(6, to: &history))
        timeline.ids.removeAll { $0 == 6 }
        timeline.insert([6], after: 3)
        #expect(timeline.tell(6, to: &history))
        // The window still begins with it, and the ones after it are in neither if not here.
        #expect(history.messages.map(\.id) == ["3", "6", "4", "5"])
        timeline.move(&history)
        #expect(timeline.shown(history) == [3, 6, 4, 5, 7, 8, 9])
    }

    @Test func theFirstRowOfTheWindowMovesMoreThanAPageBack() throws {
        let timeline = Timeline(0..<12)
        var history = try timeline.opened()
        _ = try history.loadOlder(read: timeline.read)
        timeline.ids.removeAll { $0 == 8 }
        timeline.insert([8], after: 2)
        #expect(timeline.tell(8, to: &history))
        #expect(history.messages.map(\.id) == ["2", "8", "3", "4", "5", "6", "7"])
    }

    @Test func theLastOlderRowMovesTogetherWithTheFirstOfTheWindow() throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        timeline.ids = [0, 1, 2, 3, 4, 7, 5, 6, 8, 9]
        #expect(timeline.tell(5, to: &history))
        #expect(!timeline.tell(6, to: &history))
        timeline.move(&history)
        #expect(timeline.shown(history) == [3, 4, 7, 5, 6, 8, 9])
    }

    @Test func aRowBeforeTheFirstOneIsThereToRead() throws {
        let timeline = Timeline(0..<5)
        var history = try timeline.opened()
        #expect(!history.hasOlder)
        timeline.ids = [2, 0, 1, 3, 4]
        #expect(timeline.tell(0, to: &history))
        #expect(history.hasOlder)
    }

    @Test func rowsBehindAFirstOneThatMovedBackAreReadOnceItIsToldOf() throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        timeline.place(3, after: 0)
        #expect(try history.loadOlder(read: timeline.read) == 1)
        #expect(!history.hasOlder)
        #expect(timeline.tell(3, to: &history))
        #expect(timeline.shown(history) == [0, 3, 1, 2, 4, 5, 6, 7, 8, 9])
    }

    @Test func rowsAreReadThatTheLastOneHadMovedPastAndBackBeforeItIsToldOf() throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        timeline.insert(Array(10..<14), after: 9)
        timeline.place(5, after: 7)
        timeline.move(&history)
        timeline.place(5, after: 4)
        #expect(timeline.tell(5, to: &history))
        #expect(timeline.shown(history) == Array(3..<14))
    }

    @Test(arguments: [false, true])
    func aRowToldOfBeforeTheOneInFrontOfItIsShownWhereverThatOneGoes(isRemoved: Bool) throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        timeline.insert([20, 21], after: 4)
        #expect(!timeline.tell(21, to: &history))
        if isRemoved {
            timeline.remove(20)
            #expect(timeline.tellGone(20, to: &history))
        } else {
            timeline.place(20, after: 9)
            #expect(timeline.tell(20, to: &history))
        }
        #expect(history.messages.map(\.id) == ["3", "4", "21", "5"])
    }

    @Test func aRowBeforeTheFirstOneIsThereToReadAlsoWhenTheOneBeforeItWentToTheEnd() throws {
        let timeline = Timeline(0..<7)
        var history = try timeline.opened()
        timeline.insert([20, 21], after: nil)
        #expect(!timeline.tell(21, to: &history))
        timeline.place(20, after: 6)
        timeline.insert([22], after: 20)
        #expect(!timeline.tell(22, to: &history))
        #expect(!history.hasOlder)
        #expect(timeline.tell(20, to: &history))
        #expect(history.hasOlder)
    }

    @Test func moreIsThereToReadOnceTheOnlyOlderRowIsGone() throws {
        let timeline = Timeline(0..<5)
        var history = try timeline.opened()
        #expect(!history.hasOlder)
        timeline.insert([20], after: nil)
        timeline.remove(0)
        #expect(timeline.tellGone(0, to: &history))
        #expect(history.hasOlder)
        #expect(try history.loadOlder(read: timeline.read) == 1)
        #expect(timeline.shown(history) == [20, 1, 2, 3, 4])
    }

    @Test func aRowKeptWhileTheStoreFailedIsShownOnceWhenAPageHoldsItToo() throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        timeline.insert([10], after: 9)
        timeline.fails = true
        timeline.move(&history)
        timeline.fails = false
        timeline.place(6, after: 1)
        _ = try history.loadOlder(read: timeline.read)
        #expect(timeline.shown(history) == [1, 6, 2, 3, 4, 5, 7, 8, 9, 10])
    }

    @Test func aRowTheStoreFailedOnIsShownOnceWhenItBecomesTheFirst() throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        timeline.insert([10], after: 9)
        timeline.fails = true
        timeline.move(&history)
        timeline.fails = false
        _ = try history.loadOlder(read: timeline.read)
        timeline.place(6, after: nil)
        timeline.failsFrom = timeline.reads + 2
        #expect(timeline.tell(6, to: &history))
        #expect(timeline.shown(history) == [6] + Array(0..<6) + Array(7..<11))
    }

    @Test func aRowToldOfOnceItIsGoneAlreadyIsNoFailure() throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        #expect(!timeline.tell(20, to: &history))
        #expect(history.failure == nil)
        #expect(!timeline.tellGone(20, to: &history))
        #expect(timeline.shown(history) == Array(3..<10))
    }

    @Test func rowsPlacedByOneThatIsGoneAsItIsToldOfAreReadAgain() throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        timeline.insert([20, 21], after: 4)
        _ = timeline.tell(21, to: &history)
        timeline.remove(20)
        #expect(!timeline.tell(20, to: &history))
        #expect(timeline.tellGone(20, to: &history))
        #expect(history.messages.map(\.id) == ["3", "4", "21", "5"])
    }

    @Test(arguments: 1...4)
    func rowsPlacedByOneThatGoesBetweenTwoReadsAreStillRead(read: Int) throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        timeline.insert([20, 21], after: 4)
        _ = timeline.tell(21, to: &history)
        timeline.goes = (20, timeline.reads + read)
        _ = timeline.tell(20, to: &history)
        #expect(!timeline.ids.contains(20))
        _ = timeline.tellGone(20, to: &history)
        #expect(history.messages.map(\.id) == ["3", "4", "21", "5"])
        #expect(history.failure == nil)
    }

    @Test func theOthersStayWhenARowGoesWhileTheStoreCannotBeRead() throws {
        let timeline = Timeline(0..<10)
        var history = try timeline.opened()
        timeline.insert([20, 21], after: 4)
        _ = timeline.tell(21, to: &history)
        timeline.remove(20)
        timeline.fails = true
        #expect(timeline.tellGone(20, to: &history))
        #expect(timeline.shown(history) == Array(3..<10))
        #expect(history.failure is Timeline.Gone)
        timeline.fails = false
        timeline.move(&history)
        #expect(timeline.shown(history) == [3, 4, 21, 5, 6, 7, 8, 9])
        #expect(history.failure == nil)
    }

    @Test func whateverChangesInTheStoreTheChatShowsItInTheEnd() {
        for seed: UInt64 in 0..<2000 { whateverChanges(seed: seed) }
    }

    @Test func whateverChangesWhileTheStoreFailsNowAndThenTheChatShowsItInTheEnd() {
        for seed: UInt64 in 0..<2000 { whateverChanges(seed: seed, canFail: true) }
    }

    /// The store changes in every way, and what tells of it comes late: each row in its order, and
    /// the window in its own. No row is ever there twice, and once all is told the chat shows the
    /// store's newest rows with none missing.
    private func whateverChanges(seed: UInt64, canFail: Bool = false) {
        var random = SeededGenerator(state: seed)
        let timeline = Timeline(0..<Int.random(in: 0...12, using: &random))
        var history = MessageHistory()
        var changes: [Int] = []
        var windows = [timeline.newest]
        var window = timeline.newest
        var next = 100
        func tellOne() {
            if !windows.isEmpty, changes.isEmpty || Bool.random(using: &random) {
                window = windows.removeFirst()
                timeline.move(&history, to: window)
            } else if !changes.isEmpty {
                let id = changes.removeFirst()
                let isGone = !timeline.ids.contains(id)
                // MarmotKit may have told of it before it went.
                if !isGone || canFail { _ = timeline.tell(id, to: &history) }
                if isGone { _ = timeline.tellGone(id, to: &history) }
            }
        }
        for _ in 0..<40 {
            if canFail {
                let fails = Int.random(in: 0..<3, using: &random) == 0
                timeline.failsFrom = fails ? timeline.reads + 1 + Int.random(in: 0..<5, using: &random) : nil
            }
            let place = Int.random(in: 0...timeline.ids.count, using: &random)
            switch Int.random(in: 0..<10, using: &random) {
            case 0, 1:
                timeline.insert([next], at: timeline.ids.count)
                changes.append(next)
                next += 1
            case 2:
                timeline.insert([next], at: place)
                changes.append(next)
                next += 1
            case 3, 4:
                guard let id = timeline.ids.randomElement(using: &random) else { continue }
                timeline.remove(id)
                timeline.insert([id], at: min(place, timeline.ids.count))
                changes.append(id)
            case 5:
                guard let id = timeline.ids.randomElement(using: &random) else { continue }
                timeline.remove(id)
                changes.append(id)
            // The store failed, or the window begins with a row that is gone.
            case 6: _ = try? history.loadOlder(read: timeline.read)
            default: tellOne()
            }
            if Bool.random(using: &random) { windows.append(timeline.newest) }
            let shown = timeline.shown(history)
            #expect(Set(shown).count == shown.count, "seed \(seed)")
        }
        timeline.failsFrom = nil
        windows.append(timeline.newest)
        while !changes.isEmpty || !windows.isEmpty { tellOne() }
        let shown = timeline.shown(history)
        #expect(shown == timeline.ids.suffix(shown.count), "seed \(seed)")
        #expect(shown.count >= window.ids.count, "seed \(seed)")
        #expect(history.hasOlder || shown.count == timeline.ids.count, "seed \(seed)")
    }

    // MARK: A window that fills up

    @Test func theFirstMessagesStayWhenTheWindowThatHeldThemAllMovesOn() throws {
        let timeline = Timeline(0..<4)
        var history = MessageHistory()
        timeline.move(&history)
        #expect(!history.hasOlder)
        for id in 4..<9 {
            timeline.insert([id], after: id - 1)
            timeline.move(&history)
            #expect(timeline.shown(history) == Array(0...id))
            #expect(!history.hasOlder)
        }
    }

    @Test func aNewMessageAtTheEndCostsAReadOfOneRow() {
        let timeline = Timeline(0..<500, window: 200, page: 200)
        var history = MessageHistory()
        timeline.move(&history)
        for id in 500..<1000 {
            timeline.insert([id], after: id - 1)
            let (reads, rows) = (timeline.reads, timeline.rowsRead)
            _ = timeline.tell(id, to: &history)
            timeline.move(&history)
            // The first one finds nothing held yet, and reads a page.
            #expect(timeline.reads - reads <= (id == 500 ? 2 : 1))
            #expect(timeline.rowsRead - rows <= (id == 500 ? 201 : 1))
        }
        #expect(timeline.shown(history) == Array(300..<1000))
    }

    @Test func aChangeToAMessageOfTheWindowCostsTwoReadsOfOneRow() throws {
        let timeline = Timeline(0..<500, window: 200, page: 200)
        var history = try timeline.opened()
        timeline.insert([500, 501], after: 499)
        _ = timeline.tell(500, to: &history)
        _ = timeline.tell(501, to: &history)
        // As one that went out while the next was written.
        for id in 499...501 {
            let rows = timeline.rowsRead
            #expect(!timeline.tell(id, to: &history))
            #expect(timeline.rowsRead - rows <= 2)
        }
    }

    @Test func aWindowThatMovesOnByMoreThanAPageLeavesNoMessageOut() throws {
        let timeline = Timeline(0..<4)
        var history = MessageHistory()
        timeline.move(&history)
        timeline.insert(Array(4..<10), after: 3)
        timeline.move(&history)
        #expect(timeline.shown(history) == Array(0..<10))
        #expect(!history.hasOlder)
    }
}
