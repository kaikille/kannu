import Foundation

/// JSON as every device in a guest room reads it, whatever its platform: what one took and
/// another dropped would split the room. src/docs/design.md has the rules, which Foundation's
/// two readers do not follow. The rooms' events in a group are read with it too, since those
/// readers hash an object's keys as text.
enum GuestJSON {
    case null
    case bool(Bool)
    case number(Double)
    case text(String)
    case array([GuestJSON])
    case object([Key: GuestJSON])

    /// A key by its code points. Swift calls two strings equal that differ in them.
    struct Key: Hashable {
        let bytes: [UInt8]
    }

    /// A field's value is of another type than the rules give it.
    struct WrongType: Error {}

    /// A value lies inside this many arrays and objects at most.
    static let maxDepth = 32
    /// The largest whole number that JavaScript, and so the guests' page, holds exactly.
    static let maxWhole = 9_007_199_254_740_991

    /// Nil for text the rules refuse. With `holdsNumbers` a number too large or too small for a
    /// double is refused too, as in the live map's events.
    init?(_ text: some Sequence<UInt8>, holdsNumbers: Bool = false) {
        var reader = Reader(text: Array(text), holdsNumbers: holdsNumbers)
        guard let value = reader.document() else { return nil }
        self = value
    }

    var text: String? {
        if case .text(let text) = self { text } else { nil }
    }

    /// A text of `count` bytes at most. To compare or hash one as text takes Swift a time that
    /// grows with the square of the combining marks in it, so what a relay or another device sent
    /// is bounded first.
    func text(upTo count: Int) -> String? {
        text.flatMap { $0.utf8.count <= count ? $0 : nil }
    }

    var bool: Bool? {
        if case .bool(let bool) = self { bool } else { nil }
    }

    /// `1.0` is a whole number too.
    var whole: Int? {
        guard case .number(let number) = self, let whole = Int(exactly: number),
            (-Self.maxWhole...Self.maxWhole).contains(whole)
        else { return nil }
        return whole
    }

    var array: [GuestJSON]? {
        if case .array(let array) = self { array } else { nil }
    }

    /// A field of an object as `read` gives it. Nil when it is absent or null.
    func field<Value>(_ name: String, _ read: (GuestJSON) -> Value?) throws -> Value? {
        guard case .object(let fields) = self else { throw WrongType() }
        switch fields[Key(bytes: Array(name.utf8))] {
        case nil, .null?: return nil
        case let field?:
            guard let value = read(field) else { throw WrongType() }
            return value
        }
    }

    private struct Reader {
        let text: [UInt8]
        let holdsNumbers: Bool
        private var at = 0

        init(text: [UInt8], holdsNumbers: Bool) {
            self.text = text
            self.holdsNumbers = holdsNumbers
        }

        mutating func document() -> GuestJSON? {
            // What is no UTF-8 comes back repaired, and so changed.
            guard String(decoding: text, as: UTF8.self).utf8.elementsEqual(text), let value = value(depth: 0)
            else { return nil }
            skipSpace()
            return at == text.count ? value : nil
        }

        private var next: UInt8? { at < text.count ? text[at] : nil }

        private mutating func skipSpace() {
            while let next, next == 0x20 || next == 0x09 || next == 0x0a || next == 0x0d { at += 1 }
        }

        private mutating func take(_ word: String) -> Bool {
            guard text[at...].starts(with: word.utf8) else { return false }
            at += word.utf8.count
            return true
        }

        private mutating func value(depth: Int) -> GuestJSON? {
            guard depth <= GuestJSON.maxDepth else { return nil }
            skipSpace()
            switch next {
            case UInt8(ascii: "{"): return object(depth: depth)
            case UInt8(ascii: "["): return array(depth: depth)
            case UInt8(ascii: "\""): return string().map { .text(String(decoding: $0, as: UTF8.self)) }
            default:
                if take("true") { return .bool(true) }
                if take("false") { return .bool(false) }
                if take("null") { return .null }
                return number()
            }
        }

        private mutating func object(depth: Int) -> GuestJSON? {
            var fields: [Key: GuestJSON] = [:]
            at += 1
            skipSpace()
            if take("}") { return .object(fields) }
            while true {
                skipSpace()
                guard next == UInt8(ascii: "\""), let key = string() else { return nil }
                skipSpace()
                guard take(":"), let value = value(depth: depth + 1),
                    fields.updateValue(value, forKey: Key(bytes: key)) == nil
                else { return nil }
                skipSpace()
                if take("}") { return .object(fields) }
                guard take(",") else { return nil }
            }
        }

        private mutating func array(depth: Int) -> GuestJSON? {
            var values: [GuestJSON] = []
            at += 1
            skipSpace()
            if take("]") { return .array(values) }
            while true {
                guard let value = value(depth: depth + 1) else { return nil }
                values.append(value)
                skipSpace()
                if take("]") { return .array(values) }
                guard take(",") else { return nil }
            }
        }

        private mutating func string() -> [UInt8]? {
            var read: [UInt8] = []
            at += 1
            while let byte = next {
                at += 1
                switch byte {
                case UInt8(ascii: "\""): return read
                case 0..<0x20: return nil
                case UInt8(ascii: "\\"):
                    guard let scalar = escaped() else { return nil }
                    read.append(contentsOf: String(scalar).utf8)
                default: read.append(byte)
                }
            }
            return nil
        }

        private mutating func escaped() -> Unicode.Scalar? {
            guard let byte = next else { return nil }
            at += 1
            switch byte {
            case UInt8(ascii: "\""), UInt8(ascii: "\\"), UInt8(ascii: "/"): return Unicode.Scalar(byte)
            case UInt8(ascii: "b"): return "\u{8}"
            case UInt8(ascii: "f"): return "\u{c}"
            case UInt8(ascii: "n"): return "\n"
            case UInt8(ascii: "r"): return "\r"
            case UInt8(ascii: "t"): return "\t"
            case UInt8(ascii: "u"):
                guard let first = unit() else { return nil }
                guard UTF16.isLeadSurrogate(first) else { return Unicode.Scalar(first) }
                guard take("\\u"), let second = unit(), UTF16.isTrailSurrogate(second) else { return nil }
                return Unicode.Scalar(0x10000 + (UInt32(first & 0x3ff) << 10 | UInt32(second & 0x3ff)))
            default: return nil
            }
        }

        private mutating func unit() -> UInt16? {
            guard at + 4 <= text.count else { return nil }
            var unit: UInt16 = 0
            for byte in text[at..<(at + 4)] {
                guard let digit = Character(Unicode.Scalar(byte)).hexDigitValue else { return nil }
                unit = unit << 4 | UInt16(digit)
            }
            at += 4
            return unit
        }

        private mutating func number() -> GuestJSON? {
            let start = at
            _ = take("-")
            guard take("0") || digits() else { return nil }
            if take("."), !digits() { return nil }
            if take("e") || take("E") {
                _ = take("+") || take("-")
                guard digits() else { return nil }
            }
            // One too large to hold is no whole number, and no fault in a field nobody reads.
            let number = Double(String(decoding: text[start..<at], as: UTF8.self)) ?? .infinity
            if holdsNumbers {
                // Swift reads one that is too small as zero.
                let digits = text[start..<at].prefix { $0 | 0x20 != UInt8(ascii: "e") }
                let isZero = !digits.contains { (UInt8(ascii: "1")...UInt8(ascii: "9")).contains($0) }
                guard number.isFinite, number != 0 || isZero else { return nil }
            }
            return .number(number)
        }

        private mutating func digits() -> Bool {
            let start = at
            while let next, (UInt8(ascii: "0")...UInt8(ascii: "9")).contains(next) { at += 1 }
            return at > start
        }
    }
}
