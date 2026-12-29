import Foundation
import Testing

@testable import KannuCore

/// The events of a location share: the two in the group and the one on the relays, with the two
/// position events src/docs/map.md gives every platform, which Node made.
@Suite struct LocationSignalTests {
    static let share = "a1000000000000000000000000000001"
    static let key = "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"
    static let author = "f9308a019258c31049344f85f89d5229b531c845836f99b08601f113bce036f9"
    static let place = Position(latitude: 60.169856, longitude: 24.938379, accuracy: 12, measuredAt: 1_766_480_000)
    static let sent = 1_766_480_005

    static let positionJSON =
        #"{"content":"oKGio6SlpqeoqaqrnTodTibpOI5QSaW/Zg7i5EacdyGkjnpZqiIE6hDFVzvgQmnGnBpgCmawJrx6"#
        + #"WLnIcC1wfFrgKk5xcikohkq0zZScpU8QhcTA1MLfOK/u7JrtK4uE5eG5Ws5VHrqRum20r6QLiyOOr7u++yZwpajNC"#
        + #"ARwQY7+FbscD+/+hJR10m3lMZBf82KgNxd53qsyarH2qPmNS57w2qzd7Z3Vj+cUC+Y4P5GWSmA2oioLAk/ylsFXBt"#
        + #"24IkaOHqKiVhl8oj93FBZs6UDxm83TfWDvaQQSlXLJxMgfQ/iYzeF4xX3m+kdIcRIBmU35H+CcYn9iK2BfK53iH6l"#
        + #"yUKdLjY1KRRMIsso70VWfmPqYysel6GpM15A=","created_at":1766480005,"id":"b672e529a87f8f566256a1"#
        + #"020a909d9d6697a140e5236c18f31b811e32bae78b","kind":34830,"pubkey":"f9308a019258c31049344f85"#
        + #"f89d5229b531c845836f99b08601f113bce036f9","sig":"63e7c45612a53f568cd26a1a90f8ad8d37efae0776"#
        + #"b7b3b25650317f28a7c0fc4e14910f72c6e0ca90d80e03c243165afb7647127ad01fe7271009ee22274aa7","ta"#
        + #"gs":[["d","position"],["expiration","1766566405"]]}"#
    static let closingJSON =
        #"{"content":"oKGio6SlpqeoqaqrnToZQyHpOMsQEOL/JQzi5EHReTCyl2JMvC4Gpl+LVSHyVmffjwJzHX+8JOgp"#
        + #"WqPZZztmaELwOl5hfit+hFClkJScpU8QhcTA1MLfOK/u7JrtK4uE5eG5Ws5VHrqRum20r6QLiyOOr7u++yZwpajNC"#
        + #"ARwQY7+FbscD+/+hJR10m3lMZBf82KgNxd53qsyarH2qPmNS57w2qzd7Z3Vj+cUC+Y4P5GWSmA2oioLAk/ylsFXBt"#
        + #"24IkaOHqKiVhl8oj93FBZs6UDxm83TfWDvaQQSlXLJxMgfQ/iYzeF4xX3m+kdIcRIBmU35H+CcYn9iK2BfK53iH6l"#
        + #"yUKdLjY1KRRMIsg9o82mGapdkW8SNe6aBqmU=","created_at":1766480006,"id":"ed7fa35d4745c04a9bb19a"#
        + #"770250d149885ea01b66732b5b7bd4f6ab30a2f7d4","kind":34830,"pubkey":"f9308a019258c31049344f85"#
        + #"f89d5229b531c845836f99b08601f113bce036f9","sig":"d5818f186909e8228c7fd175468032758ad0d4a667"#
        + #"c73fe89d13af7eaa63f2d278dcb945ff4ec0555dcebfa9718229746c7271bfc33f5bdec836a4719d906707","ta"#
        + #"gs":[["d","position"],["expiration","1766566406"]]}"#

    /// A key whose secret half is 63 zeros and a digit.
    static func numbered(_ digit: Int) -> GuestKey {
        GuestKey(secretHex: String(repeating: "0", count: 63) + String(digit))!
    }

    private static func read(_ json: String) -> PositionEvent? {
        GuestJSON(json.utf8).flatMap(GuestRoomEvent.init).map(PositionEvent.init)
    }

    /// Gives an event the id and the signature of what it holds, whatever that is.
    private static func signedAgain(_ event: PositionEvent, by key: GuestKey = numbered(3)) -> PositionEvent {
        let tags = event.tags.map { "[" + $0.map { "\"\($0)\"" }.joined(separator: ",") + "]" }.joined(separator: ",")
        let hash = GuestRoomCrypto.sha256(
            Data(#"[0,"\#(event.pubkey)",\#(event.createdAt),\#(event.kind),[\#(tags)],"\#(event.content)"]"#.utf8))
        var signed = event
        signed.id = hash.hex
        signed.sig = key.signature(over: hash)!.hex
        return signed
    }

    private static func filled(_ text: String, to length: Int = PositionEvent.textBytes) -> Data {
        var bytes = Data(text.utf8)
        bytes.append(contentsOf: repeatElement(UInt8(ascii: " "), count: length - bytes.count))
        return bytes
    }

    /// A position's event around any text, filled up with spaces.
    private static func holding(_ text: Data) -> PositionEvent {
        var event = made(nil)
        event.content = GuestRoomCrypto.seal(text, key: Data(hex: key)!, associatedData: Data(hex: author)!)!
            .base64EncodedString()
        return signedAgain(event)
    }
    private static func holding(_ text: String) -> PositionEvent { holding(filled(text)) }

    private static func text(of event: PositionEvent) -> Data? {
        GuestRoomCrypto.open(
            Data(base64Encoded: event.content)!, key: Data(hex: key)!, associatedData: Data(hex: event.pubkey)!)
    }

    private static func made(_ position: Position?) -> PositionEvent {
        PositionEvent(position, author: numbered(3), key: key, createdAt: sent)!
    }

    private static func position(_ latitude: Double, _ longitude: Double, _ accuracy: Int, _ measuredAt: Int) -> Position {
        Position(latitude: latitude, longitude: longitude, accuracy: accuracy, measuredAt: measuredAt)
    }

    /// Fields to add to an event: ones that only a later version knows, and ones that no reader
    /// takes.
    private static let unknown = [
        #""a":1,"b":{"a":1},"c":[{"a":1},{"a":1}]"#,
        // Inside 32 objects and lists, the event among them.
        #""a":"# + String(repeating: "[", count: 31) + "1" + String(repeating: "]", count: 31),
        "\"a\":\"\u{7f} \u{80} \u{7ff} \u{800} \u{d7ff} \u{ffff} \u{10000} \u{10ffff}\"",
        #""a":[0,-0,0.0,0e999,0.000e-999,1e-300]"#,
    ]
    private static let unreadable = [
        #""v":1"#, #""\u0076":1"#, #""a":1,"a":1"#, #""a":{"b":1,"b":2}"#, #""a":[1,{"b":[{"c":1,"c":2}]}]"#,
        #""a":1e999"#, #""a":[{"b":-1e999}]"#, #""a":1e-999"#, #""a":[{"b":-0.01E-999}]"#,
        #""a":"# + String(repeating: "[", count: 32) + "1" + String(repeating: "]", count: 32),
    ]
    /// Texts of no UTF-8, which no Swift string can hold.
    private static let broken: [[UInt8]] = [
        [0x80], [0xc3], [0xc3, 0x28], [0xc1, 0xbf], [0xe0, 0x9f, 0xbf], [0xe2, 0x82, 0x28], [0xed, 0xa0, 0x80],
        [0xf0, 0x8f, 0xbf, 0xbf], [0xf4, 0x90, 0x80, 0x80], [0xf5, 0x80, 0x80, 0x80],
    ]

    // MARK: The group's notices

    @Test func aNoticeIsWrittenAsTheSpecHasIt() {
        let on = LocationShareNotice(
            share: Self.share, at: 1_766_480_000_000, author: Self.author, key: Self.key, until: 1_766_483_600)
        let start = #"{"at":1766480000000,"author":"\#(Self.author)","key":"\#(Self.key)","share":"\#(Self.share)","#
        #expect(on.kind == 4840)
        #expect(on.content == start + #""until":1766483600,"v":1}"#)
        var open = on
        open.until = nil
        #expect(open.content == start + #""v":1}"#)
        let off = LocationShareNotice.off(Self.share)
        #expect(off.kind == 4841)
        #expect(off.content == #"{"share":"\#(Self.share)","v":1}"#)
        for notice in [on, open, off] {
            #expect(LocationShareNotice.parse(kind: notice.kind, content: notice.content) == notice)
        }
    }

    @Test func aNoticeIsReadInAnyOrderAndWithFieldsNobodyKnows() {
        #expect(
            LocationShareNotice.parse(kind: 4841, content: #"{"v":1,"later":[1],"share":"\#(Self.share)"}"#)
                == .off(Self.share))
    }

    @Test func aNoticeWithAKeyTwiceOrANumberNobodyHoldsIsIgnored() {
        let on = #"{"at":1,"author":"\#(Self.author)","key":"\#(Self.key)","share":"\#(Self.share)","v":1,"#
        let off = #"{"share":"\#(Self.share)","v":1,"#
        for fields in Self.unknown {
            #expect(LocationShareNotice.parse(kind: 4840, content: on + fields + "}") != nil, "\(fields)")
            #expect(LocationShareNotice.parse(kind: 4841, content: off + fields + "}") != nil, "\(fields)")
        }
        for fields in Self.unreadable {
            #expect(LocationShareNotice.parse(kind: 4840, content: on + fields + "}") == nil, "\(fields)")
            #expect(LocationShareNotice.parse(kind: 4841, content: off + fields + "}") == nil, "\(fields)")
        }
    }

    @Test func aNoticeOfMoreThanAKilobyteIsIgnored() {
        let on = LocationShareNotice(
            share: Self.share, at: 1, author: String(repeating: "1", count: 64), key: String(repeating: "2", count: 64))
        for notice in [on, .off(Self.share)] {
            let start = String(notice.content.dropLast()) + #","later":""#
            // Two bytes to a letter, so that characters are not counted.
            let filling = String(repeating: "\u{e4}", count: (1024 - start.utf8.count - 2) / 2)
            let padding = String(repeating: "x", count: (1024 - start.utf8.count - 2) % 2)
            let content = start + filling + padding + "\"}"
            #expect(content.utf8.count == 1024)
            #expect(LocationShareNotice.parse(kind: notice.kind, content: content) == notice)
            #expect(LocationShareNotice.parse(kind: notice.kind, content: start + filling + padding + "x\"}") == nil)
        }
    }

    @Test func aMalformedNoticeIsIgnored() {
        let a = "\"\(Self.author)\""
        let k = "\"\(Self.key)\""
        let s = "\"\(Self.share)\""
        func on(_ at: String, _ author: String, _ key: String, _ share: String, _ rest: String = #","v":1"#) -> String {
            #"{"at":\#(at),"author":\#(author),"key":\#(key),"share":\#(share)\#(rest)}"#
        }
        func parses(_ content: String, kind: UInt64 = 4840) -> Bool {
            LocationShareNotice.parse(kind: kind, content: content) != nil
        }
        #expect(parses(on("1", a, k, s)))
        #expect(parses(on("9007199254740991", a, k, s)))
        // Another phone's fast clock can push at past the share's end.
        #expect(parses(on("5000", a, k, s, #","until":4,"v":1"#)))

        let cut = String(a.dropLast(2)) + "\""
        for content in [
            "", "[]", "not json", on("-1", a, k, s), on("1.5", a, k, s), on("9007199254740992", a, k, s),
            on("\"1\"", a, k, s), on("1", a.replacingOccurrences(of: "f9308", with: "F9308"), k, s), on("1", cut, k, s),
            on("1", a, cut, s), on("1", a, "null", s), on("1", a, k, k), on("1", a, k, "7"), on("1", a, k, s, ""),
            on("1", a, k, s, #","v":2"#), on("1", a, k, s, #","v":"1""#), on("1", a, k, s, #","until":-1,"v":1"#),
            on("1", a, k, s, #","until":1.5,"v":1"#), on("1", a, k, s, #","until":"1","v":1"#),
            on("1", a, k, s, #","until":null,"v":1"#), #"{"author":\#(a),"key":\#(k),"share":\#(s),"v":1}"#,
            #"{"at":1,"key":\#(k),"share":\#(s),"v":1}"#, #"{"at":1,"author":\#(a),"share":\#(s),"v":1}"#,
            #"{"at":1,"author":\#(a),"key":\#(k),"v":1}"#,
        ] {
            #expect(!parses(content), "\(content)")
        }
        for content in [#"{"v":1}"#, #"{"share":"a1","v":1}"#, #"{"share":\#(s),"v":2}"#] {
            #expect(!parses(content, kind: 4841), "\(content)")
        }
        #expect(!parses(on("1", a, k, s), kind: 4842))
    }

    // MARK: The position's event

    @Test func theTwoEventsOfTheSpecOpen() throws {
        let position = try #require(Self.read(Self.positionJSON))
        #expect(position.isSound)
        #expect(position.expiration == Self.sent + 86400)
        #expect(position.open(key: Self.key) == .position(Self.place))
        #expect(position.json == Self.positionJSON)

        let closing = try #require(Self.read(Self.closingJSON))
        #expect(closing.isSound)
        #expect(closing.expiration == Self.sent + 1 + 86400)
        #expect(closing.open(key: Self.key) == .end)
        #expect(closing.json == Self.closingJSON)
    }

    @Test func theTwoEventsOfTheSpecAreMadeByteForByte() {
        let nonce = Data(0xa0...0xab)
        let zeros = Data(count: 32)
        let position = PositionEvent(
            Self.place, author: Self.numbered(3), key: Self.key, createdAt: Self.sent, nonce: nonce, auxiliaryRand: zeros)
        #expect(position?.json == Self.positionJSON)
        let closing = PositionEvent(
            nil, author: Self.numbered(3), key: Self.key, createdAt: Self.sent + 1, nonce: nonce, auxiliaryRand: zeros)
        #expect(closing?.json == Self.closingJSON)
    }

    @Test func aPositionsEventIsMadeAsTheSpecHasIt() {
        let event = Self.made(Self.place)
        #expect(event.pubkey == Self.author)
        #expect(event.createdAt == Self.sent)
        #expect(event.kind == 34830)
        #expect(event.tags == [["d", "position"], ["expiration", "1766566405"]])
        #expect(
            Self.text(of: event)
                == Self.filled(#"{"acc":12,"lat":60.169856,"lon":24.938379,"ts":1766480000,"v":1}"#))
        #expect(Self.text(of: Self.made(nil)) == Self.filled(#"{"end":true,"v":1}"#))
        #expect(event.id == Self.signedAgain(event).id)
        #expect(event.isSound)
        #expect(event.open(key: Self.key) == .position(Self.place))
        #expect(event.frame == #"["EVENT",\#(event.json)]"#)
        // Twelve bytes made anew for each event.
        #expect(event.content.prefix(16) != Self.made(Self.place).content.prefix(16))
    }

    @Test func theSizeDoesNotTellAPositionFromAnEnd() {
        let longest = Self.position(-89.123456, -179.123456, 100_000, Self.sent)
        for event in [Self.made(Self.place), Self.made(longest), Self.made(nil)] {
            #expect(event.content.utf8.count == 380)
        }
    }

    @Test func numbersAreWrittenAndReadWithAPoint() throws {
        for (position, start) in [
            (Self.position(0.00001, -0.000001, 0, Self.sent), #"{"acc":0,"lat":0.00001,"lon":-0.000001,"ts":"#),
            (Self.position(-0.0000001, 0, 5, Self.sent), #"{"acc":5,"lat":0,"lon":0,"ts":"#),
            (Self.position(-33.5, 180, 5, Self.sent), #"{"acc":5,"lat":-33.5,"lon":180,"ts":"#),
            (Self.position(1.23456789, -100.1, 5, Self.sent), #"{"acc":5,"lat":1.234568,"lon":-100.1,"ts":"#),
            (Self.position(60, -179.9999996, 5, Self.sent), #"{"acc":5,"lat":60,"lon":-180,"ts":"#),
        ] {
            let event = Self.made(position)
            #expect(Self.text(of: event) == Self.filled(start + #"\#(Self.sent),"v":1}"#))
            let opened = try #require(event.open(key: Self.key)?.position)
            #expect(abs(opened.latitude - position.latitude) <= 0.0000005)
            #expect(abs(opened.longitude - position.longitude) <= 0.0000005)
        }
    }

    @Test func aPositionThatIsNotSoundIsNeverSent() {
        func isSent(_ latitude: Double, _ longitude: Double, _ accuracy: Int, _ measuredAt: Int = Self.sent) -> Bool {
            let position = Self.position(latitude, longitude, accuracy, measuredAt)
            return PositionEvent(position, author: Self.numbered(3), key: Self.key, createdAt: Self.sent) != nil
        }
        #expect(isSent(90, 180, 100_000))
        #expect(isSent(-90, -180, 0))
        #expect(!isSent(90.1, 0, 5))
        #expect(!isSent(-90.1, 0, 5))
        #expect(!isSent(0, 180.1, 5))
        #expect(!isSent(0, -180.1, 5))
        #expect(!isSent(.nan, 0, 5))
        #expect(!isSent(0, .infinity, 5))
        // A phone that does not know its accuracy gives a negative one.
        #expect(!isSent(0, 0, -1))
        #expect(!isSent(0, 0, 100_001))
        #expect(isSent(0, 0, 5, Self.sent - 3600))
        #expect(!isSent(0, 0, 5, Self.sent - 3601))
    }

    @Test func aPositionTheSatellitesDateLaterIsOfTheTimeItIsSent() {
        let opened = Self.made(Self.position(1.5, 2.5, 5, Self.sent + 30)).open(key: Self.key)
        #expect(opened?.position?.measuredAt == Self.sent)
    }

    @Test func anEventChangedOnItsWayIsNotSound() {
        func changed(_ text: String, at offset: Int = 0) -> String {
            var bytes = Array(text.utf8)
            bytes[offset] = bytes[offset] == UInt8(ascii: "a") ? UInt8(ascii: "b") : UInt8(ascii: "a")
            return String(decoding: bytes, as: UTF8.self)
        }
        let sound = Self.made(Self.place)
        #expect(sound.isSound)
        var event = sound
        event.content = changed(sound.content, at: 40)
        #expect(!event.isSound)
        event = sound
        event.createdAt += 1
        #expect(!event.isSound)
        event = sound
        event.id = changed(sound.id)
        #expect(!event.isSound)
        event = sound
        event.sig = changed(sound.sig)
        #expect(!event.isSound)
        // Whole, but signed by another key than it names.
        #expect(!Self.signedAgain(sound, by: Self.numbered(4)).isSound)
    }

    @Test func anEventOfAnotherShapeIsNotSound() {
        func isSound(_ change: (inout PositionEvent) -> Void) -> Bool {
            var event = Self.made(Self.place)
            change(&event)
            return Self.signedAgain(event).isSound
        }
        func isSound(expiringAt expiration: String) -> Bool { isSound { $0.tags[1][1] = expiration } }
        #expect(isSound { _ in })
        #expect(isSound(expiringAt: String(Self.sent + 86400)))

        #expect(!isSound { $0.kind = 34831 })
        #expect(!isSound { $0.tags.append(["t", "x"]) })
        #expect(!isSound { $0.tags.removeLast() })
        #expect(!isSound { $0.tags[0][1] = "place" })
        #expect(!isSound { $0.tags.swapAt(0, 1) })
        // A relay can change a tag and leave the id and the signature as they were.
        var tagged = Self.made(Self.place)
        tagged.tags[0][1] = "place"
        #expect(!tagged.isSound)
        // Any other day's end would tell something of the share's.
        for expiration in [
            String(Self.sent + 86399), String(Self.sent + 86401), "0\(Self.sent + 86400)", "+\(Self.sent + 86400)", "",
            "99999999999999999999",
        ] {
            #expect(!isSound(expiringAt: expiration), "\(expiration)")
        }
        #expect(!Self.holding(Self.filled(#"{"end":true,"v":1}"#, to: 258)).isSound)
        #expect(!Self.holding(Self.filled(#"{"end":true,"v":1}"#, to: 200)).isSound)
    }

    @Test func aPositionOpensOnlyUnderItsShare() {
        #expect(Self.made(Self.place).open(key: "f" + Self.key.dropFirst()) == nil)
        // Another share's author under the same key: the event names it, the encryption does not.
        var moved = Self.made(Self.place)
        moved.pubkey = Self.numbered(4).publicKey
        moved = Self.signedAgain(moved, by: Self.numbered(4))
        #expect(moved.isSound)
        #expect(moved.open(key: Self.key) == nil)
    }

    @Test func theTextIsReadInAnyOrderAndWithFieldsNobodyKnows() {
        #expect(
            Self.holding(#"{"v":1,"ts":\#(Self.sent),"speed":{"kmh":[4]},"lon":2,"acc":5,"lat":1.5}"#).open(key: Self.key)
                == .position(Self.position(1.5, 2, 5, Self.sent)))
        #expect(
            Self.holding(#"{"acc":5,"end":true,"lat":1.5,"lon":2,"ts":\#(Self.sent),"v":1}"#).open(key: Self.key) == .end)
        #expect(Self.holding(#"{"end":true,"lat":"x","v":1}"#).open(key: Self.key) == .end)
    }

    @Test func aTextWithAKeyTwiceOrBrokenIsIgnored() {
        for fields in Self.unknown {
            #expect(Self.holding(#"{"end":true,"v":1,\#(fields)}"#).open(key: Self.key) == .end, "\(fields)")
        }
        for fields in Self.unreadable {
            #expect(Self.holding(#"{"end":true,"v":1,\#(fields)}"#).open(key: Self.key) == nil, "\(fields)")
        }
        for bytes in Self.broken {
            var text = Data(#"{"end":true,"v":1,"a":""#.utf8) + bytes + Data(#""}"#.utf8)
            text.append(contentsOf: repeatElement(UInt8(ascii: " "), count: PositionEvent.textBytes - text.count))
            #expect(Self.holding(text).open(key: Self.key) == nil, "\(bytes)")
        }
    }

    @Test func aMalformedTextIsIgnored() {
        let at = String(Self.sent)
        func text(_ acc: String, _ lat: String, _ lon: String, _ ts: String, v: String = "1") -> String {
            #"{"acc":\#(acc),"lat":\#(lat),"lon":\#(lon),"ts":\#(ts),"v":\#(v)}"#
        }
        #expect(Self.holding(text("5", "1.5", "2", at)).isSound)
        for sound in [
            text("5", "1.5", "2", at), text("5", "1.5e-3", "2E1", at), text("5", "1.5", "2", String(Self.sent - 3600)),
        ] {
            #expect(Self.holding(sound).open(key: Self.key) != nil, "\(sound)")
        }
        for malformed in [
            "", "[]", text("5", "90.1", "2", at), text("5", "1.5", "-180.1", at), text("-1", "1.5", "2", at),
            text("100001", "1.5", "2", at), text("5.5", "1.5", "2", at), text("5", "\"1.5\"", "2", at),
            text("5", "null", "2", at), text("5", "1.5", "2", at, v: "2"), text("5", "1.5", "2", String(Self.sent + 1)),
            text("5", "1.5", "2", String(Self.sent - 3601)), #"{"lat":1.5,"lon":2,"ts":\#(at),"v":1}"#,
            #"{"acc":5,"lon":2,"ts":\#(at),"v":1}"#, #"{"acc":5,"lat":1.5,"ts":\#(at),"v":1}"#,
            #"{"acc":5,"lat":1.5,"lon":2,"v":1}"#, #"{"acc":5,"lat":1.5,"lon":2,"ts":\#(at)}"#, #"{"end":false,"v":1}"#,
            #"{"end":1,"v":1}"#, #"{"end":null,"v":1}"#, #"{"acc":5,"end":false,"lat":1.5,"lon":2,"ts":\#(at),"v":1}"#,
            #"{"end":true,"v":2}"#,
        ] {
            #expect(Self.holding(malformed).open(key: Self.key) == nil, "\(malformed)")
        }
        // Lengths that Base64 writes with as many characters as the right one.
        for length in [255, 257] {
            let event = Self.holding(Self.filled(text("5", "1.5", "2", at), to: length))
            #expect(event.isSound)
            #expect(event.open(key: Self.key) == nil, "\(length)")
        }
    }

    @Test func aRelayIsAskedForTheNewestOfEachAuthor() {
        #expect(
            PositionEvent.request(["aa", "bb"])
                == ##"["REQ","kannu",{"#d":["position"],"authors":["aa","bb"],"kinds":[34830]}]"##)
    }
}
