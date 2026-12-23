import Foundation

extension AttributedString {
    /// A message's text as it was written, with its http and https addresses as links. The text is
    /// another person's, so nothing in it is read as Markdown, and only an address that is written
    /// out in full and opens as it reads becomes a link.
    public init(messageText text: String) {
        self.init(text)
        // These embed, override or isolate the direction of the text after them, addresses too.
        guard !text.unicodeScalars.contains(where: Self.directionMarks.contains) else { return }
        var rest = text.startIndex..<text.endIndex
        for _ in 0..<Self.mostLinks {
            guard let start = text.range(
                of: Self.beginning, options: [.regularExpression, .caseInsensitive], range: rest)?.lowerBound
            else { return }
            let shown = Self.address(in: text[start...], isSlanted: text[..<start].last == "_")
            rest = shown.endIndex..<text.endIndex
            guard let url = Self.url(String(shown)), Self.opens(url, asWritten: String(shown)),
                let range = Range(shown.startIndex..<shown.endIndex, in: self)
            else { continue }
            self[range].link = url
        }
    }

    /// SwiftUI draws a text with many links slowly: one with 8000 took 6 seconds.
    static let mostLinks = 100

    // Not NSDataDetector: a message of 14000 letters can hold it for 6 seconds. Japanese and Thai,
    // among others, put no space before an address.
    private static let beginning = #"(?<![\p{Latin}\p{Nd}])https?://"#

    private static let directionMarks = CharacterSet(charactersIn: "\u{202A}"..."\u{202E}")
        .union(CharacterSet(charactersIn: "\u{2066}"..."\u{2069}"))

    /// The blocks of the letters that are written from right to left.
    private static let rightToLeft: [ClosedRange<Unicode.Scalar>] = [
        "\u{590}"..."\u{8FF}", "\u{FB1D}"..."\u{FDFF}", "\u{FE70}"..."\u{FEFF}", "\u{10800}"..."\u{10FFF}",
        "\u{1E800}"..."\u{1EFFF}",
    ]

    /// The address a text begins with, without the sentence around it: it ends at a closing bracket
    /// that was not opened in it, and before the punctuation at its end. One between underscores,
    /// which other chat apps draw slanted, ends before those.
    private static func address(in text: Substring, isSlanted: Bool) -> Substring {
        var open: [Unicode.Scalar: Int] = [:]
        var address = text.unicodeScalars.prefix { scalar in
            switch scalar {
            case "(", "[", "{": open[scalar, default: 0] += 1
            case ")": return close("(")
            case "]": return close("[")
            case "}": return close("{")
            case "<", ">", "\"", "\u{3001}", "\u{3002}", "\u{300C}", "\u{300D}": return false
            default: return !scalar.properties.isWhitespace
            }
            return true
        }
        func close(_ bracket: Unicode.Scalar) -> Bool {
            open[bracket, default: 0] -= 1
            return open[bracket, default: 0] >= 0
        }
        while let last = address.last,
            last.isASCII
                ? ".,;:!?'".unicodeScalars.contains(last) || (isSlanted && last == "_")
                : CharacterSet.punctuationCharacters.contains(last)
        { address.removeLast() }
        return Substring(address)
    }

    /// Encodes what a URL cannot hold after the host. URL does so too, but encodes the escapes
    /// beside such a letter a second time.
    private static func url(_ text: String) -> URL? {
        let host = text.unicodeScalars.dropFirst("https://".count).prefix { !"/?#".unicodeScalars.contains($0) }
        let encoded = text[host.endIndex...].addingPercentEncoding(
            withAllowedCharacters: .urlQueryAllowed.union(CharacterSet(charactersIn: "%#")))
        return encoded.flatMap { URL(string: text[..<host.endIndex] + $0, encodingInvalidCharacters: false) }
            ?? URL(string: text)
    }

    private static func opens(_ url: URL, asWritten text: String) -> Bool {
        guard url.host()?.isEmpty == false,
            // Before an @ stands a user name, which can look like the address of another site.
            url.user(percentEncoded: true) == nil, url.password(percentEncoded: true) == nil,
            !hidesItsEnd(text)
        else { return false }
        if url.absoluteString == text { return true }
        // Nil for an escape that is no UTF-8, and two of those are not the same address.
        guard let opened = url.absoluteString.removingPercentEncoding else { return false }
        return opened == text.removingPercentEncoding
    }

    /// Whether a character turns the direction of the text beside it, or shows nothing.
    private static func hidesItsEnd(_ text: String) -> Bool {
        var last: Unicode.Scalar = "/"
        return text.unicodeScalars.contains { scalar in
            defer { last = scalar }
            // Asks for the coloured picture of the emoji before it.
            if scalar == "\u{FE0F}", last.properties.isEmoji, !last.isASCII { return false }
            return [.control, .format].contains(scalar.properties.generalCategory)
                || scalar.properties.isDefaultIgnorableCodePoint || scalar == "\u{2800}" || scalar == "\u{FFFC}"
                || rightToLeft.contains { $0 ~= scalar }
        }
    }
}
