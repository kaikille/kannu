import Foundation
import Testing

@testable import KannuCore

/// Which JSON a device in a guest room takes: the same as every other device there.
@Suite struct GuestJSONTests {
    private static func reads(_ json: String) -> Bool { GuestJSON(json.utf8) != nil }

    @Test func itReadsWhatJSONIs() throws {
        let json = #" { "text" : "a\"\\\/\b\f\n\r\t\u00e4\ud83d\ude00ä😀" , "list" : [ 1 , -0.5e+1 , true , false , null , [ ] , { } ] } "#
        let value = try #require(GuestJSON(json.utf8))
        #expect(try value.field("text", \.text) == "a\"\\/\u{8}\u{c}\n\r\t\u{e4}\u{1f600}\u{e4}\u{1f600}")
        let list = try #require(try value.field("list", \.array))
        #expect(list.map(\.whole) == [1, -5, nil, nil, nil, nil, nil])
        #expect(list.map(\.bool) == [nil, nil, true, false, nil, nil, nil])
        #expect(list.last?.array == nil)
        for json in ["0", "-0", #""""#, "1E9", "1e400", "\t[\r\n]"] { #expect(Self.reads(json), "\(json)") }
    }

    @Test func itRefusesWhatJSONIsNot() {
        for json in [
            "", " ", "nul", "True", "01", "-", "+1", ".5", "1.", "1.e5", "1e", "0x10", "NaN", "Infinity", "[1,]", "[,1]",
            "[1 2]", "[1", "]", "{", #"{"a"}"#, #"{"a":}"#, #"{"a":1,}"#, "{a:1}", #"{1:1}"#, "'a'", #""a"#, #""\x""#,
            #""\u12""#, #""\u12g4""#, #""\u+123""#, "\"\n\"", "\"\u{0}\"", "1 1", "{} {}", "[]x", "// a\n1",
        ] {
            #expect(!Self.reads(json), "\(json)")
        }
    }

    @Test func itRefusesTextThatIsNoUTF8() {
        let quote = UInt8(ascii: "\"")
        #expect(GuestJSON([quote, 0xc3, 0xa4, quote]) != nil)
        for bytes: [UInt8] in [[0xc3], [0xff], [0xc0, 0x80], [0xed, 0xa0, 0x80], [0xf4, 0x90, 0x80, 0x80]] {
            #expect(GuestJSON([quote] + bytes + [quote]) == nil, "\(bytes)")
        }
        #expect(!Self.reads("\u{feff}1"))
        #expect(Self.reads("\"\u{feff}\""))
        #expect(GuestJSON("1".utf16.flatMap { [UInt8($0 & 0xff), UInt8($0 >> 8)] }) == nil)
    }

    @Test func itRefusesHalfASurrogatePair() {
        for half in [#"\ud83d"#, #"\ude00"#, #"\ud83dx"#, #"\ud83d\n"#, #"\ud83d\u0041"#, #"\ud83d\ud83d"#, #"\ude00\ud83d"#] {
            #expect(!Self.reads(#"{"a":"\#(half)"}"#), "\(half)")
            #expect(!Self.reads(#"{"\#(half)":1}"#), "\(half)")
        }
    }

    @Test func itRefusesAKeyWrittenTwice() throws {
        #expect(!Self.reads(#"{"a":1,"a":1}"#))
        #expect(!Self.reads(#"{"a":1,"\u0061":2}"#))
        #expect(!Self.reads(#"[{"b":[{"a":null,"c":1,"a":2}]}]"#))
        #expect(Self.reads(#"[{"a":1},{"a":{"a":1}}]"#))
        // Two keys, although Swift calls the strings equal.
        let json = "{\"\u{e4}\":1,\"a\u{308}\":2}"
        let value = try #require(GuestJSON(json.utf8))
        #expect(try value.field("\u{e4}", \.whole) == 1)
        #expect(try value.field("a\u{308}", \.whole) == 2)
    }

    @Test func itRefusesAValueInMoreThan32Containers() {
        func nested(_ depth: Int, _ open: String, _ close: String, _ value: String) -> String {
            String(repeating: open, count: depth) + value + String(repeating: close, count: depth)
        }
        for (open, close) in [("[", "]"), (#"{"a":"#, "}")] {
            #expect(Self.reads(nested(32, open, close, "1")))
            #expect(!Self.reads(nested(33, open, close, "1")))
        }
        // An array in 32 others may be there as long as it holds nothing.
        #expect(Self.reads(nested(33, "[", "]", "")))
        #expect(!Self.reads(nested(34, "[", "]", "")))
        #expect(!Self.reads(nested(100_000, "[", "]", "")))
    }

    @Test func aFieldIsAbsentOrOfItsType() throws {
        let value = try #require(GuestJSON(#"{"whole":1.0,"half":0.5,"text":"1","none":null,"no":false}"#.utf8))
        #expect(try value.field("whole", \.whole) == 1)
        #expect(try value.field("none", \.whole) == nil)
        #expect(try value.field("nowhere", \.whole) == nil)
        for name in ["half", "text", "no"] {
            #expect(throws: GuestJSON.WrongType.self) { try value.field(name, \.whole) }
        }
        #expect(throws: GuestJSON.WrongType.self) { try value.field("whole", \.text) }
        #expect(throws: GuestJSON.WrongType.self) { try value.field("whole", \.bool) }
        #expect(throws: GuestJSON.WrongType.self) { try GuestJSON.array([]).field("whole", \.whole) }
        for (number, whole) in [
            ("9007199254740991", 9_007_199_254_740_991), ("-9007199254740991", -9_007_199_254_740_991),
            ("9007199254740992", nil), ("-9007199254740992", nil), ("1e400", nil), ("-0", 0),
        ] {
            #expect(GuestJSON(number.utf8)?.whole == whole, "\(number)")
        }
    }

    // MARK: Texts that take seconds to compare

    /// 160 KB on one letter, which Swift takes about 4 seconds to compare or hash as text, and
    /// about 20 milliseconds to read.
    static let slow = "a" + String(repeating: "\u{301}", count: 40_000) + String(repeating: "\u{316}", count: 40_000)

    /// What the work gives, and whether it took under a second of this thread's own time, whatever
    /// else runs.
    static func timed<Value>(_ work: () throws -> Value) rethrows -> (value: Value, isQuick: Bool) {
        let start = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID)
        let value = try work()
        return (value, clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - start < 1_000_000_000)
    }

    @Test func aRelaysMessageIsBoundedBeforeItIsCompared() {
        for message in [
            #"["\#(Self.slow)","\#(Self.id)",true,""]"#, #"["OK","\#(Self.slow)",true,""]"#,
            #"["EVENT","kannu",\#(Self.event.replacingOccurrences(of: Self.id, with: Self.slow))]"#,
        ] {
            let (isNone, isQuick) = Self.timed { GuestRelayMessage(message) == nil }
            #expect(isNone && isQuick, "\(message.prefix(12))")
        }
    }

    // MARK: What a relay says

    private static let id = String(repeating: "a1", count: 32)
    private static let event =
        #"{"id":"\#(id)","pubkey":"b2","created_at":1800000000,"kind":24810,"tags":[["h","c3"]],"content":"d4","sig":"e5"}"#

    private static func event(in message: String) -> GuestRoomEvent? {
        if case .event(let event)? = GuestRelayMessage(message) { event } else { nil }
    }

    @Test func aRelaysMessageIsRead() throws {
        let event = try #require(Self.event(in: #"["EVENT","kannu",\#(Self.event)]"#))
        #expect(event.id == Self.id)
        #expect(event.pubkey == "b2")
        #expect(event.createdAt == 1_800_000_000)
        #expect(event.kind == 24810)
        #expect(event.tags == [["h", "c3"]])
        #expect(event.content == "d4")
        #expect(event.sig == "e5")
        guard case .answer(Self.id, true, "")? = GuestRelayMessage(#"["OK","\#(Self.id)",true,""]"#),
            case .answer(Self.id, false, "blocked: no")? = GuestRelayMessage(#"["OK","\#(Self.id)",false,"blocked: no"]"#),
            case .closed? = GuestRelayMessage(#"["CLOSED","kannu","error: later"]"#)
        else { throw Unexpected() }
        for other in [
            #"["EOSE","kannu"]"#, #"["NOTICE","hello"]"#, "[]", "{}", "EVENT", #"["EVENT","kannu"]"#, #"["OK","\#(Self.id)"]"#,
            #"["OK","\#(Self.id)","true",""]"#, #"["OK",1,true,""]"#, #"["EVENT","kannu",\#(Self.event),1]"#,
        ] {
            #expect(GuestRelayMessage(other) == nil, "\(other)")
        }
    }

    @Test func anEventWithAFieldOfAnotherTypeIsNone() {
        for (field, value, isEvent) in [
            (#""created_at":1800000000"#, #""created_at":1800000000.0"#, true),
            (#""created_at":1800000000"#, #""created_at":"1800000000""#, false),
            (#""created_at":1800000000"#, #""created_at":0.5"#, false),
            (#""created_at":1800000000"#, #""created_at":9007199254740992"#, false),
            (#""created_at":1800000000"#, #""created_at":null"#, false),
            (#""kind":24810"#, #""kind":"24810""#, false),
            (#""kind":24810"#, #""kind":true"#, false),
            (#""id":"\#(Self.id)""#, #""id":1"#, false),
            (#""pubkey":"b2""#, #""pubkey":["b2"]"#, false),
            (#""content":"d4""#, #""content":{}"#, false),
            (#""sig":"e5""#, #""sig":null"#, false),
            (#""sig":"e5""#, #""sig":"e5","more":[{"b":1.5}]"#, true),
            (#""sig":"e5""#, #""sig":"e5","id":"\#(Self.id)""#, false),
            (#""sig":"e5""#, #""sig":"e5","more":"\ud83d""#, false),
            (#"[["h","c3"]]"#, #"[["h",3]]"#, false),
            (#"[["h","c3"]]"#, #"["h","c3"]"#, false),
            (#"[["h","c3"]]"#, #""h""#, false),
        ] {
            let message = #"["EVENT","kannu",\#(Self.event.replacingOccurrences(of: field, with: value))]"#
            #expect((Self.event(in: message) != nil) == isEvent, "\(value)")
        }
    }

    /// The message's array and the event's object are the first two of the 32.
    @Test func theDepthCountsFromTheRelaysMessage() {
        for (depth, isEvent) in [(30, true), (31, false)] {
            let more = String(repeating: "[", count: depth) + "1" + String(repeating: "]", count: depth)
            let deep = Self.event.replacingOccurrences(of: #""sig":"e5""#, with: #""sig":"e5","more":\#(more)"#)
            #expect((Self.event(in: #"["EVENT","kannu",\#(deep)]"#) != nil) == isEvent, "\(depth)")
        }
    }
}

private struct Unexpected: Error {}
