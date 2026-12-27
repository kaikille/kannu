import Foundation
import KannuCore
import Synchronization

/// The app's engine, with a note of how far each link's descriptions came, which tells a call that
/// got no answer from one whose networks do not reach each other.
final class WatchedEngine: CallEngine {
    struct Descriptions {
        var isOffered = false
        var isComplete = false
    }

    private let engine: WebRTCCallEngine
    private let changesFingerprint: Bool
    private let noted = Mutex<[String: Descriptions]>([:])

    init(_ engine: WebRTCCallEngine, changesFingerprint: Bool) {
        self.engine = engine
        self.changesFingerprint = changesFingerprint
    }

    var descriptions: [Descriptions] { noted.withLock { Array($0.values) } }

    func start() async throws {
        noted.withLock { $0 = [:] }
        try await engine.start()
    }
    func stop() async { await engine.stop() }
    func setPlaying(_ plays: Bool, link: String) async { await engine.setPlaying(plays, link: link) }
    func setVolume(_ percent: Int, link: String) async { await engine.setVolume(percent, link: link) }
    func sound(link: String) async -> LinkSound? { await engine.sound(link: link) }
    func route(link: String) async -> LinkRoute? { await engine.route(link: link) }

    func offer(link: String) async throws -> String {
        let sdp = sent(try await engine.offer(link: link))
        noted.withLock { $0[link, default: Descriptions()].isOffered = true }
        return sdp
    }
    func answer(link: String, offer: String) async throws -> String {
        let sdp = sent(try await engine.answer(link: link, offer: offer))
        noted.withLock { $0[link, default: Descriptions()].isComplete = true }
        return sdp
    }
    func accept(answer: String, link: String) async throws {
        try await engine.accept(answer: answer, link: link)
        noted.withLock { $0[link, default: Descriptions()].isComplete = true }
    }
    func close(link: String) async { await engine.close(link: link) }
    func updates() async -> AsyncStream<CallLinkUpdate> { await engine.updates() }

    var canShareScreen: Bool { false }
    func startScreenShare() async throws -> Bool { false }
    func stopScreenShare() async {}
    func screenUpdates() async -> AsyncStream<CallScreenUpdate> { await engine.screenUpdates() }
    func screenFrames(link: String) async -> AsyncStream<ScreenFrame> { await engine.screenFrames(link: link) }

    /// With `changesFingerprint`, the last digit of the certificate's fingerprint is another one.
    private func sent(_ sdp: String) -> String {
        guard changesFingerprint else { return sdp }
        return sdp.components(separatedBy: "\r\n").map { line in
            guard line.hasPrefix("a=fingerprint:") else { return line }
            return line.dropLast() + (line.last == "0" ? "1" : "0")
        }.joined(separator: "\r\n")
    }
}
