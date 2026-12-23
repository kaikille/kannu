import Foundation
import Testing

@testable import KannuCore

@Suite struct MessageTextTests {
    private func links(_ text: String) -> [String: String] {
        let shown = AttributedString(messageText: text)
        #expect(String(shown.characters) == text)
        var links: [String: String] = [:]
        for run in shown.runs { if let url = run.link { links[String(shown[run.range].characters)] = url.absoluteString } }
        return links
    }

    @Test(arguments: [
        ("see https://example.com/a?b=c&d=e#f.", "https://example.com/a?b=c&d=e#f"),
        ("(http://example.com:8080/x)", "http://example.com:8080/x"),
        ("Https://example.com", "Https://example.com"),
        ("https://en.wikipedia.org/wiki/Foo_(bar)", "https://en.wikipedia.org/wiki/Foo_(bar)"),
        ("👩‍👩‍👧 https://example.com\nmoi", "https://example.com"),
        ("have you seen (https://example.com/a?b=(c))?!", "https://example.com/a?b=(c)"),
        ("”https://example.com/a/”, sanoi hän…", "https://example.com/a/"),
        ("<https://example.com/a>", "https://example.com/a"), ("[x](https://example.com/a).", "https://example.com/a"),
        ("say \"https://example.com/a\" now", "https://example.com/a"),
        ("https://example.com/%E4", "https://example.com/%E4"),
        ("(https://example.com/a).Moi", "https://example.com/a"), ("(https://a.fi/x_(y))-z", "https://a.fi/x_(y)"),
        ("https://a.fi/x_(y)_z", "https://a.fi/x_(y)_z"), ("_https://example.com/a_", "https://example.com/a"),
        ("https://example.com/a_", "https://example.com/a_"), ("見てhttps://example.com", "https://example.com"),
        ("https://example.com/a、次", "https://example.com/a"), ("https://example.com/a。次", "https://example.com/a"),
        ("「https://example.com/a」を見て", "https://example.com/a"),
    ])
    func anAddressWrittenOutOpensAsItReads(text: String, address: String) {
        #expect(links(text) == [address: address])
    }

    @Test func anAddressBesideAnotherIsALinkOfItsOwn() {
        #expect(
            links("[eka](https://a.fi/x),[toka](https://a.fi/y)")
                == ["https://a.fi/x": "https://a.fi/x", "https://a.fi/y": "https://a.fi/y"])
    }

    @Test(arguments: [
        ("https://example.com/pää", "https://example.com/p%C3%A4%C3%A4"),
        ("https://example.com/s?q=pää%20kipu", "https://example.com/s?q=p%C3%A4%C3%A4%20kipu"),
        ("https://example.com/list?filter[]=a%20b", "https://example.com/list?filter%5B%5D=a%20b"),
        ("https://example.com/#a#b", "https://example.com/#a%23b"),
        ("https://example.com/\u{2764}\u{FE0F}", "https://example.com/%E2%9D%A4%EF%B8%8F"),
    ])
    func whatAURLCannotHoldIsShownAsWritten(text: String, opened: String) {
        #expect(links(text) == [text: opened])
    }

    @Test(arguments: [
        "example.com", "www.example.com", "a@example.com", "mailto:a@example.com", "ftp://example.com/a",
        "javascript:alert(1)", "file:///etc/hosts", "kannu://x", "tel:+358401234567", "example.com/%FF",
        "www.example.com/%E4", "https://", "https:///a", "https://...", "https:example.com", "xhttps://example.com",
        "ähttps://example.com", "7https://example.com",
    ])
    func nothingButAWebAddressIsALink(text: String) {
        #expect(links(text).isEmpty)
    }

    /// The first one's e is the Cyrillic letter, and the two after it lead to evil.example.
    @Test(arguments: [
        "https://\u{0435}xample.com", "https://bank.example@evil.example/x", "https://bank.example:x@evil.example",
        "https://example.com/a\u{202E}moc", "https://example.com/a\u{200F}moc", "http://exämple.com",
        "https://\u{0435}xample.com/%FF", "https://\u{0435}xample.com/?q=%FF", "http://p\u{0430}ypal.com/%C3%28",
        "https://example.com/ä%FF", "https://\u{0435}xample.com/ä%20",
    ])
    func anAddressThatMayReadAsAnotherIsNoLink(text: String) {
        #expect(!links(text).keys.contains(text))
        for (shown, address) in links(text) { #expect(shown == address) }
    }

    /// Drawn, one that opens evil.example can read as an address of bank.com.
    @Test(arguments: [
        "see \u{202E}https://evil.example/moc.knab//:sptth", "\u{2067}moi\nhttps://evil.example",
        "\u{200F}https://evil.example/\u{05BE}/https://bank.com/login",
        "\u{200F}https://evil.example/\u{07FA}/https://bank.com/login",
        "\u{200F}https://evil.example/\u{0627}/https://bank.com",
        "\u{200F}https://evil.example/\u{FB1D}/https://bank.com",
        "\u{200F}https://evil.example/\u{FE8D}/https://bank.com",
        "\u{200F}https://evil.example/\u{10900}/https://bank.com",
        "\u{200F}https://evil.example/\u{1E900}/https://bank.com",
        "https://evil.example/\u{3164}https://bank.com", "https://evil.example/\u{FFF9}https://bank.com",
        "https://evil.example/\u{1}https://bank.com", "https://evil.example/\u{2800}https://bank.com",
        "https://evil.example/\u{FFFC}https://bank.com", "https://evil.example/a\u{FE0F}https://bank.com",
        "https://evil.example/1\u{FE0F}https://bank.com",
    ])
    func whatTurnsOrHidesTheTextLeavesNoLink(text: String) {
        #expect(links(text).isEmpty)
    }

    /// They turn the line they begin, and the address still reads as it is.
    @Test(arguments: ["\u{200F}https://example.com/a", "\u{61C}https://example.com/a"])
    func aMarkThatTurnsOnlyItsLineLeavesTheLink(text: String) {
        #expect(links(text) == ["https://example.com/a": "https://example.com/a"])
    }

    /// The longest text the default relay lets through is about 750000 bytes. NSDataDetector takes
    /// minutes for the first of these at that length. One at a time, since the limit is told only
    /// while a thread is free.
    @Test(
        .serialized, .timeLimit(.minutes(1)),
        arguments: [
            "https://a.bc/(", "https://a.bc/)", "https://", "https://a@", "https://ä", "https://a.bc/\u{301}",
            "http://a ", "https://ä.fi ", "http:/", "%FF)", "_https://a_", "%20",
        ])
    func noTextHoldsTheViewUp(part: String) {
        let text = "https://a.bc/" + String(repeating: part, count: 750_000 / part.utf8.count)
        #expect(String(AttributedString(messageText: text).characters) == text)
    }

    /// SwiftUI takes the square of their number to draw them.
    @Test func onlyTheFirstAddressesOfALongListAreLinks() {
        let count = AttributedString.mostLinks + 50
        let shown = AttributedString(messageText: String(repeating: "http://a ", count: count))
        #expect(shown.runs.count { $0.link != nil } == AttributedString.mostLinks)
        #expect(shown.runs.first?.link != nil)
    }

    @Test func markdownStaysAsItWasWritten() {
        let text = "**bold** _it_ `code` [bank](https://evil.example/x) # one\n1. two"
        #expect(links(text) == ["https://evil.example/x": "https://evil.example/x"])
        #expect(AttributedString(messageText: text).runs.allSatisfy { $0.inlinePresentationIntent == nil })
    }

    @Test func eachDayOfTheReadersOwnCalendarBeginsOnce() throws {
        func message(
            _ id: String, _ time: String, _ content: ChatMessage.Content = .text("hello")
        ) throws -> ChatMessage {
            var message = ChatMessage.test(id, content: content)
            message.sentAt = try Date(time, strategy: .iso8601)
            return message
        }
        let conversation = Conversation.test(messages: [
            try message(
                "s", "2026-12-23T12:00:00Z",
                .system(.init(kind: .memberLeft, actorName: "Bob", subjectName: nil, groupName: nil))),
            try message("a", "2026-12-22T21:00:00Z"), try message("b", "2026-12-22T21:59:00Z"),
            try message("c", "2026-12-22T22:00:00Z"), try message("d", "2026-12-23T11:00:00Z"),
        ])
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = try #require(TimeZone(identifier: "Europe/Helsinki"))
        #expect(conversation.dayStarts(in: calendar) == ["a", "c"])
        calendar.timeZone = .gmt
        #expect(conversation.dayStarts(in: calendar) == ["a", "d"])
        #expect(Conversation.test().dayStarts(in: calendar).isEmpty)
    }

    /// MarmotKit keeps a message that failed below all that came after it.
    @Test func aDayBeginsOnceAndNeverBelowALaterOne() {
        var messages = ["monday", "tuesday", "failed on sunday", "sent on tuesday"].map { ChatMessage.test($0) }
        for (index, day) in [0.0, 1, -1, 1].enumerated() {
            messages[index].sentAt = Date(timeIntervalSince1970: day * 86400)
        }
        messages[2].delivery = .failed
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = .gmt
        #expect(Conversation.test(messages: messages).dayStarts(in: calendar) == ["monday", "tuesday"])
    }

    @Test func aChatIsFollowedOnlyFromItsEnd() {
        var place = ChatPlace()
        #expect(place.isAtEnd)
        // A message of 1300 points comes, and the view goes after it.
        place.viewMoved(from: 700, to: 700, end: 2000)
        #expect(place.isAtEnd)
        place.viewMoved(from: 700, to: 2000, end: 2000)
        #expect(place.isAtEnd)
        // Up inside that message, and a new one comes below.
        place.viewMoved(from: 2000, to: 1900, end: 2000)
        #expect(!place.isAtEnd)
        place.viewMoved(from: 1900, to: 1900, end: 2100)
        #expect(!place.isAtEnd)
        place.viewMoved(from: 1900, to: 2095, end: 2100)
        #expect(place.isAtEnd)
    }

    @Test func theEndIsShownOnlyWhileItIsOnTheScreen() {
        var place = ChatPlace()
        #expect(!place.showsEnd)
        place.viewMoved(from: 0, to: 2000, end: 2000)
        #expect(place.showsEnd)
        // A message comes, and the view has still to follow.
        place.viewMoved(from: 2000, to: 2000, end: 2070)
        #expect(!place.showsEnd)
        place.viewMoved(from: 2000, to: 2067, end: 2070)
        #expect(!place.showsEnd)
        place.viewMoved(from: 2067, to: 2069.9, end: 2070)
        #expect(place.showsEnd)
    }

    @Test func aViewThatMovesShowsNoOlderMessagesThanBefore() {
        let conversation = Conversation.test(messages: [.test("a"), .test("b"), .test("c")])
        #expect(conversation.starting(at: "b").messages.map(\.id) == ["b", "c"])
        #expect(conversation.starting(at: nil) == conversation)
        #expect(conversation.starting(at: "gone") == conversation)
    }
}
