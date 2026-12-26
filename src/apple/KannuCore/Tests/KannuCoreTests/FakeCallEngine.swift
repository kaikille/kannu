import Foundation
@testable import KannuCore

/// A call engine that connects nothing and records what it was asked. Its descriptions are
/// "offer:" and "answer:" followed by the engine's name for the link.
actor FakeCallEngine: CallEngine {
    private(set) var startCount = 0
    private(set) var stopCount = 0
    private(set) var isMuted = false
    private(set) var offered: [String] = []
    private(set) var answered: [(link: String, offer: String)] = []
    private(set) var accepted: [(link: String, answer: String)] = []
    private(set) var closed: [String] = []
    /// By link, whether its sound is played, for the links that were ever told.
    private(set) var playing: [String: Bool] = [:]
    /// By link, how loud it is played, in percent.
    private(set) var volumes: [String: Int] = [:]
    /// Whether a sound is played, each time it was told, in order.
    private(set) var toldToPlay: [Bool] = []
    var startFailure: KannuError?
    var acceptFailure: KannuError?
    var offerFailure: KannuError?
    /// Makes an offer take until it is false again, as gathering candidates does.
    var holdsOffers = false
    /// Makes a start take until it is false again, as the question for the microphone does.
    var holdsStarts = false
    var holdsStops = false
    /// Being told this about the microphone takes until it is nil again.
    var heldMute: Bool?
    private(set) var waitingMutes = 0
    private(set) var waitingStarts = 0
    private(set) var waitingStops = 0
    private(set) var isOn = false
    private let microphones: OpenMicrophones?
    nonisolated let canShareScreen: Bool
    /// What the person does in the picker: true picks something, false nothing.
    var picks = true
    var shareFailure: KannuError?
    private(set) var isSharingScreen = false
    private(set) var shareStarts = 0
    private(set) var shareStops = 0

    private var feeds: [AsyncStream<CallLinkUpdate>.Continuation] = []
    private var screenFeeds: [AsyncStream<CallScreenUpdate>.Continuation] = []
    private var pictureFeeds: [String: [AsyncStream<ScreenFrame>.Continuation]] = [:]

    init(canShareScreen: Bool = true, microphones: OpenMicrophones? = nil) {
        self.canShareScreen = canShareScreen
        self.microphones = microphones
    }

    func set(startFailure: KannuError?) { self.startFailure = startFailure }
    func set(acceptFailure: KannuError?) { self.acceptFailure = acceptFailure }
    func set(offerFailure: KannuError?) { self.offerFailure = offerFailure }
    func set(holdsOffers: Bool) { self.holdsOffers = holdsOffers }
    func set(holdsStarts: Bool) { self.holdsStarts = holdsStarts }
    func set(holdsStops: Bool) { self.holdsStops = holdsStops }
    func set(heldMute: Bool?) { self.heldMute = heldMute }
    func emit(_ state: CallLinkState, on link: String) {
        feeds.forEach { $0.yield(CallLinkUpdate(link: link, state: state)) }
    }
    var openFeeds: Int { feeds.count }
    func set(picks: Bool) { self.picks = picks }
    func set(shareFailure: KannuError?) { self.shareFailure = shareFailure }
    func emit(_ update: CallScreenUpdate) {
        if update == .shareEnded { isSharingScreen = false }
        screenFeeds.forEach { $0.yield(update) }
    }
    func emit(_ picture: ScreenFrame, on link: String) {
        pictureFeeds[link]?.forEach { $0.yield(picture) }
    }
    var openScreenFeeds: Int { screenFeeds.count }

    func start() async throws {
        waitingStarts += 1
        defer { waitingStarts -= 1 }
        while holdsStarts { try await Task.sleep(for: .milliseconds(5)) }
        if let startFailure { throw startFailure }
        startCount += 1
        if !isOn { await microphones?.open() }
        isOn = true
    }

    func stop() async {
        waitingStops += 1
        while holdsStops { try? await Task.sleep(for: .milliseconds(5)) }
        waitingStops -= 1
        stopCount += 1
        isSharingScreen = false
        if isOn { await microphones?.close() }
        isOn = false
    }
    func setMuted(_ muted: Bool) async {
        waitingMutes += 1
        while heldMute == muted { try? await Task.sleep(for: .milliseconds(5)) }
        waitingMutes -= 1
        isMuted = muted
    }
    func setPlaying(_ plays: Bool, link: String) async {
        playing[link] = plays
        toldToPlay.append(plays)
    }

    func setVolume(_ percent: Int, link: String) async { volumes[link] = percent }

    func offer(link: String) async throws -> String {
        offered.append(link)
        if let offerFailure { throw offerFailure }
        while holdsOffers { try await Task.sleep(for: .milliseconds(5)) }
        return "offer:\(link)"
    }

    func answer(link: String, offer: String) async throws -> String {
        answered.append((link, offer))
        return "answer:\(link)"
    }

    func accept(answer: String, link: String) async throws {
        if let acceptFailure { throw acceptFailure }
        accepted.append((link, answer))
    }
    func close(link: String) async { closed.append(link) }

    func updates() async -> AsyncStream<CallLinkUpdate> {
        AsyncStream { feeds.append($0) }
    }

    func startScreenShare() async throws -> Bool {
        shareStarts += 1
        if let shareFailure { throw shareFailure }
        isSharingScreen = picks
        return picks
    }

    func stopScreenShare() async {
        shareStops += 1
        isSharingScreen = false
    }

    func screenUpdates() async -> AsyncStream<CallScreenUpdate> {
        AsyncStream { screenFeeds.append($0) }
    }

    func screenFrames(link: String) async -> AsyncStream<ScreenFrame> {
        AsyncStream { pictureFeeds[link, default: []].append($0) }
    }
}

/// Counts the engines of one device that have the microphone open.
actor OpenMicrophones {
    private(set) var count = 0
    private(set) var most = 0

    func open() {
        count += 1
        most = max(most, count)
    }

    func close() { count -= 1 }
}
