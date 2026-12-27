import Foundation
import os

/// What the voice room sent, received and dropped, for finding out why a link did not come up.
/// Debug builds only: the lines name accounts and the moments they joined.
package enum CallLog {
    #if DEBUG
    private static let logger = Logger(subsystem: "app.kannu", category: "voice")
    /// An iPhone's log cannot be read from a Mac without the phone's cooperation, a file in the
    /// app's container can: `xcrun devicectl device copy from` fetches `Library/Caches/voice.log`.
    nonisolated(unsafe) private static let file: FileHandle? = {
        guard let caches = FileManager.default.urls(for: .cachesDirectory, in: .userDomainMask).first
        else { return nil }
        let url = caches.appendingPathComponent("voice.log")
        if !FileManager.default.fileExists(atPath: url.path) {
            FileManager.default.createFile(atPath: url.path, contents: nil)
        }
        let handle = try? FileHandle(forWritingTo: url)
        _ = try? handle?.seekToEnd()
        return handle
    }()
    private static let lock = NSLock()
    nonisolated(unsafe) private static var reader: (@Sendable (String) -> Void)?
    #endif

    /// Hands the lines to `reader`, and no longer to the system's log and the file. For
    /// `kannu-peer`.
    package static func follow(_ reader: @escaping @Sendable (String) -> Void) {
        #if DEBUG
        lock.withLock { self.reader = reader }
        #endif
    }

    static func note(_ line: @autoclosure () -> String) {
        #if DEBUG
        let text = line()
        if let reader = lock.withLock({ reader }) { return reader(text) }
        logger.notice("\(text, privacy: .public)")
        let stamped = "\(Date().formatted(.iso8601)) \(text)\n"
        lock.withLock { try? file?.write(contentsOf: Data(stamped.utf8)) }
        #endif
    }
}
