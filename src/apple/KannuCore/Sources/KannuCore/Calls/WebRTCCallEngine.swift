import AVFoundation
import Foundation
@preconcurrency import LiveKitWebRTC
import Synchronization

/// The call engine on WebRTC. The only file that imports the WebRTC build, so another build
/// replaces this file and nothing else.
public actor WebRTCCallEngine: CallEngine {
    public struct Options: Sendable {
        public enum Audio: Sendable {
            case microphone
            /// No audio device at all: the engine sends silence and plays nothing. For tests,
            /// which must never open the microphone.
            case silent
            /// No audio device either: the engine sends the sound this fills in, one channel at
            /// 48 kHz, as if a microphone had recorded it. For tests.
            case made(@Sendable (UnsafeMutableBufferPointer<Int16>) -> Void)

            var isMicrophone: Bool { if case .microphone = self { true } else { false } }
        }

        public var stunServers: [String]
        /// No app sets one, see src/docs/call-tests.md.
        public var turnServer: TurnServer?
        /// A link goes through the TURN server or not at all. For tests.
        public var turnOnly = false
        public var audio: Audio
        /// Offers only this machine's loopback addresses, so a test stays off the network.
        public var loopbackOnly: Bool
        /// How long an offer or an answer waits for the device's candidates before it goes
        /// out with the ones found so far.
        public var gatheringTimeout: Duration
        /// What this device shares. Nil where it shares nothing: the iPhone.
        public var screen: (any ScreenSource)?
        /// A share whose source delivered nothing for this long sends its last picture again.
        public var screenRefresh: Duration
        /// A link's screen is off once no picture arrived on it for this long.
        public var screenTimeout: Duration
        /// What of the microphone's sound goes out, and which devices the call uses.
        public var sound: CallSound

        public init(
            stunServers: [String] = KannuConfiguration.defaultStunServers, audio: Audio = .microphone,
            loopbackOnly: Bool = false, gatheringTimeout: Duration = .seconds(2),
            screen: (any ScreenSource)? = Options.systemScreen, screenRefresh: Duration = .seconds(1),
            screenTimeout: Duration = .seconds(3), sound: CallSound = CallSound()
        ) {
            self.stunServers = stunServers
            self.audio = audio
            self.loopbackOnly = loopbackOnly
            self.gatheringTimeout = gatheringTimeout
            self.screen = screen
            self.screenRefresh = screenRefresh
            self.screenTimeout = screenTimeout
            self.sound = sound
        }

        /// The Mac's screen through the system's picker. The iPhone shares nothing.
        public static var systemScreen: (any ScreenSource)? {
            #if os(macOS)
            SystemScreenSource()
            #else
            nil
            #endif
        }
    }

    /// A server that passes on what two devices send each other where neither reaches the other. It
    /// sees their addresses and encrypted packets.
    public struct TurnServer: Sendable {
        /// Such as turn:host:3478 and turn:host:3478?transport=tcp.
        public var addresses: [String]
        public var user: String
        public var password: String

        public init(addresses: [String], user: String, password: String) {
            self.addresses = addresses
            self.user = user
            self.password = password
        }
    }

    /// Audio packets a link has sent and received, as WebRTC's statistics count them.
    package struct AudioCounters: Sendable, Equatable {
        package var packetsSent = 0
        package var packetsReceived = 0
        /// `LinkSound.signs`.
        var signs = 0
        /// The size of the sound sent, without the packets' heads.
        var bytesSent = 0
        /// The energy of the sound sent and of the sound played, which silence adds nothing to.
        var energySent = 0.0
        package var energyPlayed = 0.0

        package init() {}
    }

    /// The screen a link sends and the one it receives, as WebRTC's statistics count them, the
    /// formats by name, such as VP8.
    struct ScreenCounters: Sendable, Equatable {
        var formatSent: String?
        var picturesSent = 0
        var bytesSent = 0
        var formatReceived: String?
        var picturesReceived = 0
        /// Whether the sender's parameters ask to keep the rate and the size.
        var keepsRateAndSize = false
    }

    /// Who does one part of the processing of the microphone's sound.
    enum Processor: Sendable, Equatable { case nobody, system, webRTC, unclear }

    private let options: Options
    private var factory: LKRTCPeerConnectionFactory?
    private var audioTrack: LKRTCAudioTrack?
    /// WebRTC holds neither hook itself: let go, the gate and the sounds would no longer be asked.
    private var processing: (module: LKRTCDefaultAudioProcessingModule, capture: AudioHook, render: AudioHook)?
    private var madeMicrophone: MadeMicrophone?
    private var hearing = CallHearing()
    private var hearingWatch: Task<Void, Never>?
    private var links: [String: Link] = [:]
    /// Links that close once a sound has been heard. Nothing goes over them any more.
    private var lingering: [Link] = []
    private var share: Share?
    private var isPicking = false
    private var feed: AsyncStream<CallLinkUpdate>.Continuation?
    private var screenFeed: AsyncStream<CallScreenUpdate>.Continuation?
    /// WebRTC reports a link's states and pictures from its own threads. They pass through
    /// one stream so they reach the readers in the order they happened.
    private let reports: AsyncStream<Report>
    private let reporter: AsyncStream<Report>.Continuation
    private var forwarding: Task<Void, Never>?

    public init(options: Options = Options()) {
        self.options = options
        (reports, reporter) = AsyncStream.makeStream(of: Report.self)
    }

    deinit {
        reporter.finish()
    }

    public func start() async throws {
        guard factory == nil else { return }
        if options.audio.isMicrophone {
            guard await Self.microphoneAllowed() else { throw KannuError.microphoneDenied }
            try Self.setAudioSession(active: true)
        }
        _ = Self.ssl
        _ = Self.fieldTrials
        if forwarding == nil {
            let reports = self.reports
            forwarding = Task { [weak self] in
                for await report in reports { await self?.forward(report) }
            }
        }
        let sound = options.sound
        // Once echo and noise are out of what the microphone recorded. WebRTC sends one channel of a
        // voice, and its microphones here record one.
        let capture = AudioHook { audio, rate in
            sound.gate.process(
                UnsafeMutableBufferPointer(start: audio.rawBuffer(forChannel: 0), count: audio.frames), rate: rate)
            for channel in 1..<max(audio.channels, 1) {
                audio.rawBuffer(forChannel: channel).update(from: audio.rawBuffer(forChannel: 0), count: audio.frames)
            }
        }
        // The echo canceller reads what is played with the sounds in it, so the others do not hear them.
        let render = AudioHook { audio, rate in
            let channels = (0..<audio.channels).lazy.map {
                UnsafeMutableBufferPointer(start: audio.rawBuffer(forChannel: $0), count: audio.frames)
            }
            sound.chimes.add(to: channels, rate: rate)
        }
        let module = LKRTCDefaultAudioProcessingModule(
            config: nil, capturePostProcessingDelegate: nil, renderPreProcessingDelegate: nil)
        // Set afterwards: handed to the initialiser the capture delegate is dropped, seen in 150.7871.10.
        module.capturePostProcessingDelegate = capture
        module.renderPreProcessingDelegate = render
        let factory = LKRTCPeerConnectionFactory(
            audioDeviceModuleType: .audioEngine, bypassVoiceProcessing: false,
            encoderFactory: LKRTCDefaultVideoEncoderFactory(), decoderFactory: LKRTCDefaultVideoDecoderFactory(),
            audioProcessingModule: module)
        if case .made(let fill) = options.audio {
            let made = MadeMicrophone(fill)
            factory.audioDeviceModule.observer = made
            madeMicrophone = made
        }
        if !options.audio.isMicrophone {
            // Must hold before the module first starts its engine, which outside this mode opens
            // the microphone.
            guard factory.audioDeviceModule.setManualRenderingMode(true) == 0,
                factory.audioDeviceModule.isManualRenderingMode
            else { throw KannuError.other("WebRTC refused to run without an audio device") }
        }
        // The system's processing of the microphone lowers what other programs play, a game or music.
        // As little as it can be asked to.
        factory.audioDeviceModule.duckingLevel = .min
        if options.loopbackOnly {
            let networks = LKRTCPeerConnectionFactoryOptions()
            networks.disableNetworkMonitor = true
            networks.ignoreLoopbackNetworkAdapter = false
            networks.ignoreWiFiNetworkAdapter = true
            networks.ignoreEthernetNetworkAdapter = true
            networks.ignoreCellularNetworkAdapter = true
            networks.ignoreVPNNetworkAdapter = true
            factory.setOptions(networks)
        }
        processing = (module, capture, render)
        self.factory = factory
        // Before any link, whose sending opens the microphone: the first sound is the picked one's,
        // and a muted person's microphone is not opened.
        let hearing = options.sound.hearing()
        self.hearing = hearing.now
        use(hearing.now.devices)
        audioTrack = factory.audioTrack(with: factory.audioSource(with: nil), trackId: "audio")
        processMicrophone()
        hearingWatch = Task { [weak self] in
            for await change in hearing.changes { await self?.follow(change) }
        }
    }

    private func follow(_ now: CallHearing) {
        let before = hearing
        hearing = now
        // Of an engine that stopped, a change may still be on its way.
        guard factory != nil else { return }
        if now.isMuted != before.isMuted { links.values.forEach(send) }
        if now.isSilenced != before.isSilenced { links.values.forEach(play) }
        if now.devices != before.devices || now.tries != before.tries { use(now.devices) }
        if now.suppressesNoise != before.suppressesNoise { processMicrophone() }
    }

    /// Without a link that sends its sound WebRTC closes the microphone, and opens it again with
    /// one. A sender that has only lost its track goes on sending silence, seen in 150.7871.10. One
    /// that is only switched off opens the microphone on Android. Here it does not, and loses its
    /// track all the same.
    private func send(_ link: Link) {
        link.sender?.track = hearing.isMuted ? nil : audioTrack
        guard let parameters = link.sender?.parameters else { return }
        parameters.encodings.forEach { $0.isActive = !hearing.isMuted }
        link.sender?.parameters = parameters
    }

    /// Every sound the link receives. It has one, see `received`: were there ever more, this is still
    /// all of them.
    private func play(_ link: Link) {
        link.connection.incomingAudio.forEach { $0.isEnabled = link.isPlayed && !hearing.isSilenced }
    }

    /// Hands the choice on noise suppression to the microphone's track, which keeps it through a mute,
    /// when no link has the track. The system does its echo cancellation and its noise suppression in
    /// one, so without the latter WebRTC's own echo cancellation and gain control take over.
    private func processMicrophone() {
        // Every part is set to `automatic`: the system's where it has one.
        let result = audioTrack?.setAudioProcessingOptions(
            LKRTCAudioProcessingOptions(
                echoCancellation: true, noiseSuppression: hearing.suppressesNoise, autoGainControl: true,
                highPassFilter: true))
        if let result, !result.isSuccess {
            CallLog.note("noise suppression \(hearing.suppressesNoise), refused: \(result.message)")
        }
    }

    /// Goes over to the devices the person picked. One that is not there or does not open leaves
    /// the call on the system's default.
    private func use(_ devices: CallDevices) {
        #if os(macOS)
        guard let module = factory?.audioDeviceModule, options.audio.isMicrophone else { return }
        var refused = CallDevices()
        let microphone = devices.microphone.flatMap { id in module.inputDevices.first { $0.deviceId == id } }
        if microphone == nil || !module.trySetInputDevice(microphone) {
            refused.microphone = devices.microphone
            _ = module.trySetInputDevice(nil)
        }
        let speaker = devices.speaker.flatMap { id in module.outputDevices.first { $0.deviceId == id } }
        if speaker == nil || !module.trySetOutputDevice(speaker) {
            refused.speaker = devices.speaker
            _ = module.trySetOutputDevice(nil)
        }
        // Never the devices' own names for themselves: a Bluetooth one holds its hardware address.
        CallLog.note("devices: microphone refused \(refused.microphone != nil), speaker refused \(refused.speaker != nil)")
        options.sound.refused(refused)
        #endif
    }

    public func stop() async {
        let wasSharing = endShare()
        for id in Array(links.keys) { drop(id) }
        // No link waits for a sound any more.
        lingering.forEach { $0.connection.close() }
        lingering = []
        audioTrack = nil
        hearingWatch?.cancel()
        hearingWatch = nil
        if factory != nil {
            factory = nil
            processing = nil
            madeMicrophone = nil
            options.sound.gate.close()
            options.sound.chimes.stop()
            if options.audio.isMicrophone { try? Self.setAudioSession(active: false) }
        }
        // A picker that is still up goes too.
        if wasSharing || isPicking { await options.screen?.stop() }
    }

    public func setPlaying(_ plays: Bool, link id: String) async {
        links[id]?.isPlayed = plays
        links[id].map(play)
    }

    public func sound(link id: String) async -> LinkSound? {
        guard let connection = links[id]?.connection else { return nil }
        let counted = await connection.audioCounters()
        // The newest sound's sender comes first. The number is a share of the loudest there is.
        let level = connection.audioTransceiver?.receiver.sources.first { $0.sourceType == .SSRC }?.audioLevel?.floatValue
        return LinkSound(
            packets: counted.packetsReceived, signs: counted.signs,
            loudness: level.map { Int(SpeechFinder.loudness(ofPower: $0 * $0).rounded()) })
    }

    public func route(link id: String) async -> LinkRoute? {
        await links[id]?.connection.route()
    }

    /// WebRTC keeps the volume of a track it does not play, for when it plays it again.
    public func setVolume(_ percent: Int, link id: String) async {
        for case let track as LKRTCAudioTrack in links[id]?.connection.incomingAudio ?? [] {
            track.source.volume = Double(percent) / 100
        }
    }

    /// Whether WebRTC takes the microphone's sound.
    var isRecording: Bool { factory?.audioDeviceModule.isRecording == true }

    /// Who takes out the echo and the noise, who sets the gain and who runs the high-pass filter, as
    /// WebRTC says now.
    var processors: [Processor] {
        guard let state = factory?.audioProcessingState else { return [] }
        return [state.echoCancellation, state.noiseSuppression, state.autoGainControl, state.highPassFilter].map {
            switch $0.effective {
            case .disabled: .nobody
            case .platform: .system
            case .software: .webRTC
            default: .unclear
            }
        }
    }

    /// Whether what a link receives is played. Nil for a link that is not open.
    func isPlaying(link id: String) -> Bool? {
        guard let tracks = links[id]?.connection.incomingAudio, !tracks.isEmpty else { return nil }
        return tracks.contains(where: \.isEnabled)
    }

    /// How many sounds a link can receive. For the tests.
    func audioSections(link id: String) -> Int? {
        links[id]?.connection.transceivers.count { $0.mediaType == .audio }
    }

    public func offer(link id: String) async throws -> String {
        let link = try open(id, offering: true)
        let offer = try await link.connection.offer()
        try await link.connection.setLocal(LKRTCSessionDescription(type: .offer, sdp: offer))
        return try await description(of: link)
    }

    public func answer(link id: String, offer: String) async throws -> String {
        let offer = try Self.received(offer)
        let link = try open(id, offering: false)
        try await link.connection.setRemote(LKRTCSessionDescription(type: .offer, sdp: offer))
        // Had the offer's audio made a track of its own, it would play until told otherwise.
        play(link)
        // An answer names the formats in the offer's order otherwise, RED first.
        if let factory, let transceiver = link.connection.audioTransceiver {
            let formats = factory.rtpSenderCapabilities(forKind: kLKRTCMediaStreamTrackKindAudio).codecs
            try? transceiver.setCodecPreferences(formats, error: ())
        }
        adoptScreen(of: link, named: id)
        let answer = try await link.connection.answer()
        try await link.connection.setLocal(LKRTCSessionDescription(type: .answer, sdp: answer))
        return try await description(of: link)
    }

    public func accept(answer: String, link id: String) async throws {
        guard let link = links[id] else { throw KannuError.other("no such link") }
        try await link.connection.setRemote(LKRTCSessionDescription(type: .answer, sdp: try Self.received(answer)))
    }

    /// Another device's description as WebRTC may have it: with one audio section at most, and
    /// without the lines that name the streams in it. A link then has one audio track, which
    /// `setPlaying` switches whatever streams the device sends. RED comes first among the audio
    /// formats, so that each sound packet this device sends carries the one before it too. Audio
    /// is open both ways: offered as one way or inactive, WebRTC would leave the track this device
    /// added unused and receive on a second one, which nothing here would switch. The lines end where
    /// WebRTC ends them, at a line feed.
    static func received(_ sdp: String) throws -> String {
        var audioSections = 0
        var isInAudio = false
        /// Before the first section, where a direction holds for every section without its own.
        var isInSession = true
        let kept = sdp.utf8.split(separator: UInt8(ascii: "\n"), omittingEmptySubsequences: false).filter { line in
            if line.starts(with: "m=".utf8) {
                isInAudio = line.starts(with: "m=audio".utf8)
                isInSession = false
                if isInAudio { audioSections += 1 }
            }
            // a=ssrc: and a=ssrc-group:
            return !(isInAudio && line.starts(with: "a=ssrc".utf8))
        }
        (isInAudio, isInSession) = (false, true)
        var lines = kept.map { line -> String in
            let text = String(Substring(line))
            if line.starts(with: "m=".utf8) {
                isInAudio = line.starts(with: "m=audio".utf8)
                isInSession = false
            }
            guard isInAudio || isInSession else { return text }
            for oneWay in ["a=sendonly", "a=inactive"] where text == oneWay || text == oneWay + "\r" {
                return "a=sendrecv" + text.dropFirst(oneWay.count)
            }
            return text
        }
        guard audioSections <= 1 else { throw KannuError.other("a description with more than one audio section") }
        if let audio = lines.firstIndex(where: { $0.hasPrefix("m=audio") }) {
            lines[audio] = preferringRED(in: lines[audio], of: lines[(audio + 1)...].prefix { !$0.hasPrefix("m=") })
        }
        return lines.joined(separator: "\n")
    }

    /// The first line of an audio section with the numbers its other lines give to RED before the
    /// rest. A line reads "m=audio 9 UDP/TLS/RTP/SAVPF 111 63", then "a=rtpmap:63 red/48000/2".
    private static func preferringRED(in line: String, of section: ArraySlice<String>) -> String {
        let red = section.compactMap { attribute -> Substring? in
            let parts = attribute.split(separator: " ", maxSplits: 1)
            guard parts.count == 2, parts[0].hasPrefix("a=rtpmap:"), parts[1].lowercased().hasPrefix("red/")
            else { return nil }
            return parts[0].dropFirst("a=rtpmap:".count)
        }
        let end = line.hasSuffix("\r") ? "\r" : ""
        let fields = line.dropLast(end.count).split(separator: " ")
        guard !red.isEmpty, fields.count > 3 else { return line }
        let formats = fields[3...]
        return (fields[..<3] + formats.filter(red.contains) + formats.filter { !red.contains($0) })
            .joined(separator: " ") + end
    }

    /// WebRTC asks for no more sound once the last link is closed. So that one is closed once a sound
    /// under way or waiting has been played, and carries nothing meanwhile.
    public func close(link id: String) async {
        guard links.count == 1, let link = links[id], options.sound.chimes.isSounding() else { return drop(id) }
        links[id] = nil
        hush(link, named: id)
        lingering.append(link)
        let deadline = ContinuousClock.now + .milliseconds(500)
        while options.sound.chimes.isSounding(), ContinuousClock.now < deadline,
            (try? await Task.sleep(for: .milliseconds(20))) != nil {}
        // What the speaker still holds.
        try? await Task.sleep(until: min(.now + .milliseconds(100), deadline))
        // `stop` may have closed it meanwhile, and closing it again does nothing.
        lingering.removeAll { $0.connection === link.connection }
        link.connection.close()
    }

    public func updates() async -> AsyncStream<CallLinkUpdate> {
        feed?.finish()
        let (stream, continuation) = AsyncStream.makeStream(of: CallLinkUpdate.self)
        feed = continuation
        return stream
    }

    public nonisolated var canShareScreen: Bool { options.screen != nil }

    public func startScreenShare() async throws -> Bool {
        guard let factory, let screen = options.screen else { return false }
        guard share == nil, !isPicking else { return share != nil }
        isPicking = true
        defer { isPicking = false }
        guard let pictures = try await screen.start() else { return false }
        // The call may have ended while the person picked.
        guard self.factory === factory else {
            await screen.stop()
            return false
        }
        let source = factory.videoSource(forScreenCast: true)
        let track = factory.videoTrack(with: source, trackId: "screen")
        let feed = ScreenFeed(source: source)
        let id = UUID()
        let refresh = options.screenRefresh
        for link in links.values { link.screen?.sender.track = track }
        let pump = Task { [weak self] in
            await withTaskGroup(of: Void.self) { group in
                group.addTask {
                    for await picture in pictures { feed.send(picture) }
                }
                group.addTask {
                    while !Task.isCancelled { try? await Task.sleep(for: feed.refresh(every: refresh)) }
                }
                await group.next()
                group.cancelAll()
            }
            await self?.sourceEnded(id)
        }
        share = Share(id: id, track: track, pump: pump)
        return true
    }

    public func stopScreenShare() async {
        if endShare() { await options.screen?.stop() }
    }

    public func screenUpdates() async -> AsyncStream<CallScreenUpdate> {
        screenFeed?.finish()
        let (stream, continuation) = AsyncStream.makeStream(of: CallScreenUpdate.self)
        screenFeed = continuation
        return stream
    }

    public func screenFrames(link id: String) async -> AsyncStream<ScreenFrame> {
        guard let renderer = links[id]?.screen?.renderer else { return AsyncStream { $0.finish() } }
        return renderer.pictures()
    }

    package func audioCounters(link id: String) async -> AudioCounters? {
        guard let link = links[id] else { return nil }
        return await link.connection.audioCounters()
    }

    func screenCounters(link id: String) async -> ScreenCounters? {
        guard let link = links[id] else { return nil }
        var counters = await link.connection.screenCounters()
        counters.keepsRateAndSize = link.screen?.sender.parameters.degradationPreference == Self.keepsRateAndSize
        return counters
    }

    package var openLinks: [String] { Array(links.keys) }

    // MARK: Links

    private func open(_ id: String, offering: Bool) throws -> Link {
        guard let factory, let audioTrack else { throw KannuError.other("the call engine is not started") }
        drop(id)

        let configuration = LKRTCConfiguration()
        configuration.sdpSemantics = .unifiedPlan
        configuration.bundlePolicy = .maxBundle
        configuration.rtcpMuxPolicy = .require
        configuration.tcpCandidatePolicy = .disabled
        configuration.continualGatheringPolicy = .gatherOnce
        if !options.stunServers.isEmpty {
            configuration.iceServers = [LKRTCIceServer(urlStrings: options.stunServers)]
        }
        if let turn = options.turnServer {
            configuration.iceServers.append(
                LKRTCIceServer(urlStrings: turn.addresses, username: turn.user, credential: turn.password))
        }
        if options.turnOnly { configuration.iceTransportPolicy = .relay }
        let observer = LinkObserver(link: id, reporter: reporter)
        guard
            let connection = factory.peerConnection(
                with: configuration, constraints: LKRTCMediaConstraints(mandatoryConstraints: nil, optionalConstraints: nil),
                delegate: observer)
        else { throw KannuError.other("WebRTC could not open a link") }
        // One transceiver that sends this device's audio and receives the other's. On an
        // answering link the offer's audio section takes it over.
        let sender = connection.add(audioTrack, streamIds: ["kannu"])
        // WebRTC assumes 300 kbit/s until it has measured the link, and VideoToolbox, having
        // spent seconds of that on a share's first picture, drops the pictures after it.
        connection.setBweMinBitrateBps(nil, currentBitrateBps: Self.assumedBitrate, maxBitrateBps: nil)
        var link = Link(connection: connection, observer: observer, sender: sender)
        if hearing.isMuted { send(link) }
        play(link)
        if offering {
            let both = LKRTCRtpTransceiverInit()
            both.direction = .sendRecv
            if let transceiver = connection.addTransceiver(of: .video, init: both) {
                link.screen = screen(on: transceiver, link: id)
            }
        }
        links[id] = link
        return link
    }

    /// An answering link uses the video section its offer made: a transceiver added here
    /// would get a section of its own. An offer without one leaves the link without a screen.
    private func adoptScreen(of link: Link, named id: String) {
        guard links[id]?.connection === link.connection,
            let transceiver = link.connection.transceivers.first(where: { $0.mediaType == .video && !$0.isStopped })
        else { return }
        var refusal: NSError?
        transceiver.setDirection(.sendRecv, error: &refusal)
        links[id]?.screen = screen(on: transceiver, link: id)
    }

    /// Readies a video section to carry a screen either way, this device's from now if it
    /// shares.
    private func screen(on transceiver: LKRTCRtpTransceiver, link id: String) -> Screen {
        if let factory { try? transceiver.setCodecPreferences(Self.screenCodecs(of: factory), error: ()) }
        let renderer = ScreenRenderer(link: id, timeout: options.screenTimeout, reporter: reporter)
        let track = transceiver.receiver.track as? LKRTCVideoTrack
        track?.add(renderer)
        // Left unset, the encoder plans for 60 pictures a second, and VideoToolbox then drops
        // more of the pictures that follow a large one.
        let sending = transceiver.sender.parameters
        sending.encodings.first?.maxFramerate = 30
        // WebRTC would send fewer pictures of a screen once it finds the encoder busy.
        sending.degradationPreference = Self.keepsRateAndSize
        transceiver.sender.parameters = sending
        transceiver.sender.track = share?.track
        return Screen(sender: transceiver.sender, track: track, renderer: renderer)
    }

    /// Closes a link, if there is one by that name, and the screen it showed.
    private func drop(_ id: String) {
        guard let link = links.removeValue(forKey: id) else { return }
        if let screen = link.screen { hide(screen, of: id) }
        link.connection.close()
    }

    /// Ends the pictures of the screen a link showed, for those who draw them.
    private func hide(_ screen: Screen, of id: String) {
        screen.track?.remove(screen.renderer)
        if screen.renderer.close() { screenFeed?.yield(.screen(link: id, isOn: false)) }
    }

    /// Nothing of this device goes out on the link any more, and nothing of it is played or shown. It
    /// goes on sending silence: a sender that is switched off would close the microphone, and WebRTC
    /// would change its audio engine under the sound.
    private func hush(_ link: Link, named id: String) {
        link.sender?.track = nil
        link.connection.incomingAudio.forEach { $0.isEnabled = false }
        guard let screen = link.screen else { return }
        screen.sender.track = nil
        hide(screen, of: id)
    }

    @discardableResult
    private func endShare() -> Bool {
        guard let share else { return false }
        self.share = nil
        share.pump.cancel()
        for link in links.values { link.screen?.sender.track = nil }
        return true
    }

    private func sourceEnded(_ id: UUID) async {
        guard share?.id == id else { return }
        endShare()
        await options.screen?.stop()
        screenFeed?.yield(.shareEnded)
    }

    /// The local description once every candidate is in it, or after the timeout with the
    /// ones found by then.
    private func description(of link: Link) async throws -> String {
        await link.observer.gathered.wait(atMost: options.gatheringTimeout)
        guard let sdp = link.connection.localDescription?.sdp else {
            throw KannuError.other("WebRTC made no session description")
        }
        return options.loopbackOnly ? Self.keepingLoopbackCandidates(sdp) : sdp
    }

    private func forward(_ report: Report) {
        switch report {
        case .link(let update):
            guard links[update.link] != nil else { return }
            feed?.yield(update)
        case .screen(let link, let isOn):
            guard links[link] != nil else { return }
            screenFeed?.yield(.screen(link: link, isOn: isOn))
        }
    }

    private struct Link {
        let connection: LKRTCPeerConnection
        let observer: LinkObserver
        /// Of this device's sound.
        let sender: LKRTCRtpSender?
        /// By `setPlaying`.
        var isPlayed = true
        var screen: Screen?
    }

    /// The video section of a link: where this device's screen goes out and the other's
    /// comes in.
    private struct Screen {
        let sender: LKRTCRtpSender
        let track: LKRTCVideoTrack?
        let renderer: ScreenRenderer
    }

    private struct Share {
        let id: UUID
        let track: LKRTCVideoTrack
        let pump: Task<Void, Never>
    }

    // MARK: Pictures

    /// H.264 first, then VP8, with the entries that resend and protect their packets. Without
    /// the other codecs a description stays far below what one group event may carry.
    private static func screenCodecs(of factory: LKRTCPeerConnectionFactory) -> [LKRTCRtpCodecCapability] {
        let all = factory.rtpReceiverCapabilities(forKind: kLKRTCMediaStreamTrackKindVideo).codecs
        return ["H264", "VP8", "rtx", "red", "ulpfec"].flatMap { name in
            all.filter { $0.name.caseInsensitiveCompare(name) == .orderedSame }
        }
    }

    /// What a picture of three planes, as a software decoder makes them, reaches a view as.
    /// For the tests, which cannot build a WebRTC buffer themselves.
    static func screenFrame(width: Int, height: Int, y: [UInt8], u: [UInt8], v: [UInt8]) -> ScreenFrame? {
        let buffer = LKRTCMutableI420Buffer(width: Int32(width), height: Int32(height))
        let (chromaWidth, chromaHeight) = (Int(buffer.chromaWidth), Int(buffer.chromaHeight))
        guard y.count == width * height, u.count == chromaWidth * chromaHeight, v.count == u.count else { return nil }
        func fill(_ plane: UnsafeMutablePointer<UInt8>, stride: Int32, from values: [UInt8], width: Int, height: Int) {
            for row in 0..<height {
                for column in 0..<width { plane[row * Int(stride) + column] = values[row * width + column] }
            }
        }
        fill(buffer.mutableDataY, stride: buffer.strideY, from: y, width: width, height: height)
        fill(buffer.mutableDataU, stride: buffer.strideU, from: u, width: chromaWidth, height: chromaHeight)
        fill(buffer.mutableDataV, stride: buffer.strideV, from: v, width: chromaWidth, height: chromaHeight)
        var pictures = PictureMaker()
        return pictures.picture(of: buffer)
    }

    // MARK: Platform

    private static let ssl = LKRTCInitializeSSL()
    /// For the whole process, and only for a factory made after it. What waits over 2 seconds to
    /// be sent, WebRTC would send faster than it measured the connection to carry, and on a poor
    /// one the voice's packets are then lost with the picture's.
    private static let fieldTrials: Void = LKRTCPeerConnectionFactory.configureFieldTrials(
        "WebRTC-Pacer-DrainQueue/Disabled/")
    private static let assumedBitrate: NSNumber = 1_500_000
    private static let keepsRateAndSize = NSNumber(
        value: LKRTCDegradationPreference.maintainFramerateAndResolution.rawValue)

    private static func microphoneAllowed() async -> Bool {
        switch AVCaptureDevice.authorizationStatus(for: .audio) {
        case .authorized: true
        case .notDetermined: await AVCaptureDevice.requestAccess(for: .audio)
        default: false
        }
    }

    /// On the iPhone the app owns the audio session: WebRTC's engine uses whatever is active.
    /// The Mac has no audio session.
    private static func setAudioSession(active: Bool) throws {
        #if os(iOS)
        let session = LKRTCAudioSession.sharedInstance()
        session.lockForConfiguration()
        defer { session.unlockForConfiguration() }
        if active {
            try session.setCategory(
                .playAndRecord, mode: .voiceChat, options: [.defaultToSpeaker, .allowBluetoothHFP])
        }
        try session.setActive(active)
        #endif
    }

    static func keepingLoopbackCandidates(_ sdp: String) -> String {
        sdp.components(separatedBy: "\r\n").filter { line in
            guard line.hasPrefix("a=candidate:") else { return true }
            let fields = line.split(separator: " ")
            return fields.count > 4 && (fields[4] == "127.0.0.1" || fields[4] == "::1")
        }.joined(separator: "\r\n")
    }
}

private enum Report: Sendable {
    case link(CallLinkUpdate)
    case screen(link: String, isOn: Bool)
}

/// WebRTC calls its delegate on its own thread; this hands the two changes the engine needs on.
private final class LinkObserver: NSObject, LKRTCPeerConnectionDelegate, Sendable {
    let gathered = Gate()
    private let link: String
    private let reporter: AsyncStream<Report>.Continuation

    init(link: String, reporter: AsyncStream<Report>.Continuation) {
        self.link = link
        self.reporter = reporter
    }

    func peerConnection(_ peerConnection: LKRTCPeerConnection, didChange newState: LKRTCPeerConnectionState) {
        let state: CallLinkState
        switch newState {
        case .connected: state = .connected
        case .failed: state = .failed
        // WebRTC keeps trying a link that lost its packets, and reports failed when it gives up.
        case .connecting, .disconnected: state = .connecting
        default: return
        }
        reporter.yield(.link(CallLinkUpdate(link: link, state: state)))
    }

    func peerConnection(_ peerConnection: LKRTCPeerConnection, didChange newState: LKRTCIceGatheringState) {
        if newState == .complete { gathered.open() }
    }

    func peerConnection(_ peerConnection: LKRTCPeerConnection, didChange stateChanged: LKRTCSignalingState) {}
    func peerConnection(_ peerConnection: LKRTCPeerConnection, didAdd stream: LKRTCMediaStream) {}
    func peerConnection(_ peerConnection: LKRTCPeerConnection, didRemove stream: LKRTCMediaStream) {}
    func peerConnectionShouldNegotiate(_ peerConnection: LKRTCPeerConnection) {}
    func peerConnection(_ peerConnection: LKRTCPeerConnection, didChange newState: LKRTCIceConnectionState) {}
    func peerConnection(_ peerConnection: LKRTCPeerConnection, didGenerate candidate: LKRTCIceCandidate) {}
    func peerConnection(_ peerConnection: LKRTCPeerConnection, didRemove candidates: [LKRTCIceCandidate]) {}
    func peerConnection(_ peerConnection: LKRTCPeerConnection, didOpen dataChannel: LKRTCDataChannel) {}
}

/// Takes a link's decoded pictures on WebRTC's thread, hands them to whoever draws them and
/// says when they begin and when they stopped coming.
private final class ScreenRenderer: NSObject, LKRTCVideoRenderer, @unchecked Sendable {
    private let link: String
    private let timeout: Duration
    private let reporter: AsyncStream<Report>.Continuation
    private let lock = NSLock()
    private var readers: [UUID: AsyncStream<ScreenFrame>.Continuation] = [:]
    /// As the decoder left it. It is made into a pixel buffer only for one who reads.
    private var newest: (any LKRTCVideoFrameBuffer)?
    private var maker = PictureMaker()
    private var newestAt = ContinuousClock.now
    private var isOn = false
    private var isClosed = false

    init(link: String, timeout: Duration, reporter: AsyncStream<Report>.Continuation) {
        self.link = link
        self.timeout = timeout
        self.reporter = reporter
    }

    func setSize(_ size: CGSize) {}

    func renderFrame(_ frame: LKRTCVideoFrame?) {
        guard let buffer = frame?.buffer else { return }
        lock.withLock {
            guard !isClosed else { return }
            newest = buffer
            newestAt = .now
            if !isOn {
                isOn = true
                reporter.yield(.screen(link: link, isOn: true))
                watch()
            }
            guard !readers.isEmpty, let picture = maker.picture(of: buffer) else { return }
            for reader in readers.values { reader.yield(picture) }
        }
    }

    /// A reader gets the newest picture at once: a screen that stands still sends one a second.
    func pictures() -> AsyncStream<ScreenFrame> {
        let (stream, continuation) = AsyncStream.makeStream(of: ScreenFrame.self, bufferingPolicy: .bufferingNewest(1))
        let id = UUID()
        continuation.onTermination = { [weak self] _ in
            guard let self else { return }
            self.lock.withLock { self.readers[id] = nil }
        }
        let isOpen = lock.withLock {
            guard !isClosed else { return false }
            readers[id] = continuation
            if let newest, let picture = maker.picture(of: newest) { continuation.yield(picture) }
            return true
        }
        // Finishing calls onTermination, which takes the lock.
        if !isOpen { continuation.finish() }
        return stream
    }

    /// Ends every reader's stream. True when the screen was on.
    func close() -> Bool {
        let (wasOn, ending) = lock.withLock {
            defer {
                isClosed = true
                isOn = false
                newest = nil
                readers = [:]
            }
            return (isOn, Array(readers.values))
        }
        ending.forEach { $0.finish() }
        return wasOn
    }

    private func watch() {
        Task { [weak self, timeout] in
            var wait = timeout
            while true {
                try? await Task.sleep(for: wait)
                guard let self, let next = self.untilOff() else { return }
                wait = next
            }
        }
    }

    /// How long the newest picture still keeps the screen on. Nil once it is off, which this
    /// reports.
    private func untilOff() -> Duration? {
        lock.withLock {
            guard isOn, !isClosed else { return nil }
            let idle = ContinuousClock.now - newestAt
            if idle < timeout { return timeout - idle }
            isOn = false
            newest = nil
            reporter.yield(.screen(link: link, isOn: false))
            return nil
        }
    }
}

/// Makes pixel buffers of decoded pictures: the hardware decoder's own, or a copy of the three
/// planes a software decoder made, in a buffer used again once its reader is done with it.
private struct PictureMaker {
    private var pool: CVPixelBufferPool?
    private var width = 0
    private var height = 0

    mutating func picture(of buffer: any LKRTCVideoFrameBuffer) -> ScreenFrame? {
        if let native = buffer as? LKRTCCVPixelBuffer, !native.requiresCropping(),
            !native.requiresScaling(toWidth: native.width, height: native.height)
        {
            return ScreenFrame(native.pixelBuffer)
        }
        let planes = buffer.toI420()
        guard let made = empty(width: Int(planes.width), height: Int(planes.height)) else { return nil }
        CVPixelBufferLockBaseAddress(made, [])
        defer { CVPixelBufferUnlockBaseAddress(made, []) }
        guard let y = CVPixelBufferGetBaseAddressOfPlane(made, 0), let uv = CVPixelBufferGetBaseAddressOfPlane(made, 1)
        else { return nil }
        LKRTCYUVHelper.i420(
            toNV12: planes.dataY, srcStrideY: planes.strideY, srcU: planes.dataU, srcStrideU: planes.strideU,
            srcV: planes.dataV, srcStrideV: planes.strideV, dstY: y.assumingMemoryBound(to: UInt8.self),
            dstStrideY: Int32(CVPixelBufferGetBytesPerRowOfPlane(made, 0)),
            dstUV: uv.assumingMemoryBound(to: UInt8.self),
            dstStrideUV: Int32(CVPixelBufferGetBytesPerRowOfPlane(made, 1)), width: planes.width,
            height: planes.height)
        return ScreenFrame(made)
    }

    private mutating func empty(width: Int, height: Int) -> CVPixelBuffer? {
        if pool == nil || width != self.width || height != self.height {
            let attributes =
                [
                    kCVPixelBufferWidthKey: width, kCVPixelBufferHeightKey: height,
                    kCVPixelBufferPixelFormatTypeKey: kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange,
                    kCVPixelBufferIOSurfacePropertiesKey: [:] as CFDictionary,
                ] as CFDictionary
            pool = nil
            guard CVPixelBufferPoolCreate(nil, nil, attributes, &pool) == kCVReturnSuccess else { return nil }
            (self.width, self.height) = (width, height)
        }
        guard let pool else { return nil }
        var made: CVPixelBuffer?
        guard CVPixelBufferPoolCreatePixelBuffer(nil, pool, &made) == kCVReturnSuccess else { return nil }
        return made
    }
}

/// Puts a share's pictures into WebRTC, and the last one again while nothing new comes.
private final class ScreenFeed: @unchecked Sendable {
    private let source: LKRTCVideoSource
    private let capturer: LKRTCVideoCapturer
    private let lock = NSLock()
    private var last: ScreenFrame?
    private var lastSentAt = ContinuousClock.now
    private var lastNewAt = ContinuousClock.now
    /// VideoToolbox drops the pictures that follow a large one, by their number and not by
    /// the time between them: of a still screen sent once a second nothing arrived for many
    /// seconds. Ten a second for a while after each new picture get it past that.
    private static let catchUpTime = Duration.seconds(3)
    private static let catchUpInterval = Duration.milliseconds(100)

    init(source: LKRTCVideoSource) {
        self.source = source
        capturer = LKRTCVideoCapturer(delegate: source)
    }

    func send(_ picture: ScreenFrame) {
        lock.withLock {
            last = picture
            lastNewAt = .now
            push(picture)
        }
    }

    /// Sends the last picture again if none went out for the interval, or for the shorter one
    /// that holds right after a new picture. Returns how long until the next look is due.
    func refresh(every interval: Duration) -> Duration {
        lock.withLock {
            let now = ContinuousClock.now
            let due = now - lastNewAt < Self.catchUpTime ? min(interval, Self.catchUpInterval) : interval
            let idle = now - lastSentAt
            if idle < due { return due - idle }
            if let last { push(last) }
            return due
        }
    }

    private func push(_ picture: ScreenFrame) {
        lastSentAt = .now
        let frame = LKRTCVideoFrame(
            buffer: LKRTCCVPixelBuffer(pixelBuffer: picture.pixelBuffer), rotation: ._0,
            timeStampNs: Int64(DispatchTime.now().uptimeNanoseconds))
        source.capturer(capturer, didCapture: frame)
    }
}

/// Hands each 10 ms that passes through WebRTC's processing, with its rate, to `process`, on WebRTC's
/// thread, which may change it in place.
private final class AudioHook: NSObject, LKRTCAudioCustomProcessingDelegate, Sendable {
    private let process: @Sendable (LKRTCAudioBuffer, Int) -> Void
    private let rate = Mutex(48000)

    init(_ process: @escaping @Sendable (LKRTCAudioBuffer, Int) -> Void) {
        self.process = process
    }

    func audioProcessingInitialize(sampleRate: Int, channels: Int) {
        rate.withLock { $0 = sampleRate }
    }

    func audioProcessingProcess(audioBuffer: LKRTCAudioBuffer) {
        process(audioBuffer, rate.withLock { $0 })
    }

    func audioProcessingRelease() {}
}

/// Stands in for the microphone in a test, where WebRTC's engine runs without a device.
private final class MadeMicrophone: NSObject, LKRTCAudioDeviceModuleDelegate, Sendable {
    private let fill: @Sendable (UnsafeMutableBufferPointer<Int16>) -> Void

    init(_ fill: @escaping @Sendable (UnsafeMutableBufferPointer<Int16>) -> Void) {
        self.fill = fill
    }

    func audioDeviceModule(
        _ module: LKRTCAudioDeviceModule, engine: AVAudioEngine, configureInputFromSource source: AVAudioNode?,
        toDestination destination: AVAudioNode, format: AVAudioFormat, context: [AnyHashable: Any]
    ) -> Int {
        guard format.commonFormat == .pcmFormatInt16, format.channelCount == 1 else { return -1 }
        let node = AVAudioSourceNode(format: format) { [fill] _, _, _, buffers in
            for buffer in UnsafeMutableAudioBufferListPointer(buffers) { fill(UnsafeMutableBufferPointer(buffer)) }
            return noErr
        }
        engine.attach(node)
        engine.connect(node, to: destination, format: format)
        return 0
    }

    func audioDeviceModule(
        _ module: LKRTCAudioDeviceModule, engine: AVAudioEngine, configureOutputFromSource source: AVAudioNode,
        toDestination destination: AVAudioNode?, format: AVAudioFormat, context: [AnyHashable: Any]
    ) -> Int { 0 }
    func audioDeviceModule(_ module: LKRTCAudioDeviceModule, didCreateEngine engine: AVAudioEngine) -> Int { 0 }
    func audioDeviceModule(
        _ module: LKRTCAudioDeviceModule, willEnableEngine engine: AVAudioEngine, isPlayoutEnabled: Bool,
        isRecordingEnabled: Bool, isVoiceProcessingEnabled: Bool
    ) -> Int { 0 }
    func audioDeviceModule(
        _ module: LKRTCAudioDeviceModule, willStartEngine engine: AVAudioEngine, isPlayoutEnabled: Bool,
        isRecordingEnabled: Bool
    ) -> Int { 0 }
    func audioDeviceModule(
        _ module: LKRTCAudioDeviceModule, didStopEngine engine: AVAudioEngine, isPlayoutEnabled: Bool,
        isRecordingEnabled: Bool
    ) -> Int { 0 }
    func audioDeviceModule(
        _ module: LKRTCAudioDeviceModule, didDisableEngine engine: AVAudioEngine, isPlayoutEnabled: Bool,
        isRecordingEnabled: Bool
    ) -> Int { 0 }
    func audioDeviceModule(_ module: LKRTCAudioDeviceModule, willReleaseEngine engine: AVAudioEngine) -> Int { 0 }
    func audioDeviceModule(
        _ module: LKRTCAudioDeviceModule, didReceiveSpeechActivityEvent event: LKRTCSpeechActivityEvent
    ) {}
    func audioDeviceModuleDidUpdateDevices(_ module: LKRTCAudioDeviceModule) {}
}

/// Opens once; everyone waiting, before or after, goes on.
private final class Gate: Sendable {
    private let stream: AsyncStream<Void>
    private let continuation: AsyncStream<Void>.Continuation

    init() {
        (stream, continuation) = AsyncStream.makeStream(of: Void.self)
    }

    func open() {
        continuation.finish()
    }

    func wait(atMost timeout: Duration) async {
        let stream = self.stream
        await withTaskGroup(of: Void.self) { group in
            group.addTask { for await _ in stream {} }
            group.addTask { try? await Task.sleep(for: timeout) }
            await group.next()
            group.cancelAll()
        }
    }
}

extension LKRTCPeerConnection {
    private static let noConstraints = LKRTCMediaConstraints(mandatoryConstraints: nil, optionalConstraints: nil)

    fileprivate func offer() async throws -> String {
        try await withCheckedThrowingContinuation { continuation in
            offer(for: Self.noConstraints) { description, error in
                continuation.resume(with: Self.result(description, error))
            }
        }
    }

    fileprivate func answer() async throws -> String {
        try await withCheckedThrowingContinuation { continuation in
            answer(for: Self.noConstraints) { description, error in
                continuation.resume(with: Self.result(description, error))
            }
        }
    }

    fileprivate func setLocal(_ description: LKRTCSessionDescription) async throws {
        try await withCheckedThrowingContinuation { (continuation: CheckedContinuation<Void, Error>) in
            setLocalDescription(description) { error in
                continuation.resume(with: error.map { .failure(KannuError.other($0.localizedDescription)) } ?? .success(()))
            }
        }
    }

    fileprivate func setRemote(_ description: LKRTCSessionDescription) async throws {
        try await withCheckedThrowingContinuation { (continuation: CheckedContinuation<Void, Error>) in
            setRemoteDescription(description) { error in
                continuation.resume(with: error.map { .failure(KannuError.other($0.localizedDescription)) } ?? .success(()))
            }
        }
    }

    /// The tracks of the other device's sound. WebRTC plays a track only while it is enabled.
    fileprivate var incomingAudio: [LKRTCMediaStreamTrack] {
        transceivers.filter { $0.mediaType == .audio }.compactMap(\.receiver.track)
    }

    fileprivate var audioTransceiver: LKRTCRtpTransceiver? { transceivers.first { $0.mediaType == .audio } }

    fileprivate func audioCounters() async -> WebRTCCallEngine.AudioCounters {
        await withCheckedContinuation { continuation in
            statistics { report in
                var counters = WebRTCCallEngine.AudioCounters()
                for entry in report.statistics.values {
                    switch (entry.type, entry.values["kind"] as? String) {
                    case ("media-source", "audio"):
                        counters.energySent += entry.number("totalAudioEnergy")
                    case ("outbound-rtp", "audio"):
                        counters.packetsSent += Int(entry.number("packetsSent"))
                        counters.bytesSent += Int(entry.number("bytesSent"))
                    case ("inbound-rtp", "audio"):
                        counters.packetsReceived += Int(entry.number("packetsReceived"))
                        counters.energyPlayed += entry.number("totalAudioEnergy")
                    case ("candidate-pair", _):
                        counters.signs += Int(entry.number("requestsReceived") + entry.number("responsesReceived"))
                    case ("transport", _):
                        counters.signs += Int(entry.number("packetsReceived"))
                    default: break
                    }
                }
                continuation.resume(returning: counters)
            }
        }
    }

    /// By the pair of addresses the link uses.
    fileprivate func route() async -> LinkRoute? {
        await withCheckedContinuation { continuation in
            statistics { report in
                let entry = { (id: Any?) in (id as? String).flatMap { report.statistics[$0]?.values } }
                let transport = report.statistics.values.first {
                    $0.type == "transport" && $0.values["selectedCandidatePairId"] != nil
                }
                guard let pair = entry(transport?.values["selectedCandidatePairId"]),
                    let own = entry(pair["localCandidateId"]), let other = entry(pair["remoteCandidateId"])
                else { return continuation.resume(returning: nil) }
                if own["candidateType"] as? String == "relay" {
                    continuation.resume(returning: own["relayProtocol"] as? String == "udp" ? .turn : .turnOverTCP)
                } else {
                    continuation.resume(returning: other["candidateType"] as? String == "relay" ? .turn : .direct)
                }
            }
        }
    }

    fileprivate func screenCounters() async -> WebRTCCallEngine.ScreenCounters {
        await withCheckedContinuation { continuation in
            statistics { report in
                var counters = WebRTCCallEngine.ScreenCounters()
                for entry in report.statistics.values where entry.values["kind"] as? String == "video" {
                    if entry.type == "outbound-rtp" {
                        counters.formatSent = report.format(of: entry)
                        counters.picturesSent = Int(entry.number("framesEncoded"))
                        counters.bytesSent = Int(entry.number("bytesSent"))
                    } else if entry.type == "inbound-rtp" {
                        counters.formatReceived = report.format(of: entry)
                        counters.picturesReceived = Int(entry.number("framesDecoded"))
                    }
                }
                continuation.resume(returning: counters)
            }
        }
    }

    private static func result(_ description: LKRTCSessionDescription?, _ error: Error?) -> Result<String, Error> {
        if let description { return .success(description.sdp) }
        return .failure(KannuError.other(error?.localizedDescription ?? "WebRTC made no session description"))
    }
}

extension LKRTCStatistics {
    fileprivate func number(_ name: String) -> Double { (values[name] as? NSNumber)?.doubleValue ?? 0 }
}

extension LKRTCStatisticsReport {
    /// The name of an entry's format, such as VP8.
    fileprivate func format(of entry: LKRTCStatistics) -> String? {
        let codec = (entry.values["codecId"] as? String).flatMap { statistics[$0] }
        return (codec?.values["mimeType"] as? String)?.split(separator: "/").last.map(String.init)
    }
}
