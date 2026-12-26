import CoreVideo
import Foundation
import Synchronization
import Testing

@testable import KannuCore

#if os(macOS)
import CoreAudio
#endif

/// Real WebRTC, every engine in this one process. The engines run without an audio device and
/// offer only loopback addresses, so the tests open no microphone and send nothing to a
/// network. A screen they share is a generated one.
@Suite(.serialized) struct WebRTCCallEngineTests {
    /// Anew each time: the engines of one app share their `CallSound`, and those of two devices do not.
    static var options: WebRTCCallEngine.Options { options(screen: nil) }

    /// A still screen is sent again ten times as often as in the app and counts as off three
    /// times as soon, so the tests need not wait for either.
    static func options(screen: (any ScreenSource)?) -> WebRTCCallEngine.Options {
        WebRTCCallEngine.Options(
            stunServers: [], audio: .silent, loopbackOnly: true, gatheringTimeout: .seconds(5), screen: screen,
            screenRefresh: .milliseconds(100), screenTimeout: .seconds(1))
    }

    @Test(.timeLimit(.minutes(1)))
    func twoEnginesConnectAndCarryAudio() async throws {
        let microphoneWasIdle = Microphone.isIdle
        let alice = WebRTCCallEngine(options: Self.options)
        let bob = WebRTCCallEngine(options: Self.options)
        let aliceStates = States(await alice.updates())
        let bobStates = States(await bob.updates())
        try await alice.start()
        try await bob.start()

        let offer = try await alice.offer(link: "to-bob")
        #expect(offer.contains("m=audio"))
        #expect(offer.contains("a=fingerprint:sha-256 "))
        let candidates = offer.components(separatedBy: "\r\n").filter { $0.hasPrefix("a=candidate:") }
        #expect(!candidates.isEmpty)
        #expect(candidates.allSatisfy { $0.contains(" 127.0.0.1 ") || $0.contains(" ::1 ") })

        let answer = try await bob.answer(link: "to-alice", offer: offer)
        #expect(answer.contains("a=fingerprint:sha-256 "))
        try await alice.accept(answer: answer, link: "to-bob")
        print("[webrtc test] offer \(offer.utf8.count) bytes with \(candidates.count) candidates, answer \(answer.utf8.count) bytes")

        #expect(await until { await aliceStates.last("to-bob") == .connected })
        #expect(await until { await bobStates.last("to-alice") == .connected })

        // Encrypted audio packets arriving at both ends: the link carries media.
        #expect(await until { await (alice.audioCounters(link: "to-bob")?.packetsReceived ?? 0) > 20 })
        #expect(await until { await (bob.audioCounters(link: "to-alice")?.packetsReceived ?? 0) > 20 })
        let counted = (await alice.audioCounters(link: "to-bob"), await bob.audioCounters(link: "to-alice"))
        print("[webrtc test] audio packets: \(String(describing: counted))")
        #expect(await alice.route(link: "to-bob") == .direct)
        #expect(await bob.route(link: "to-alice") == .direct)
        #expect(await alice.route(link: "to-carol") == nil)
        if microphoneWasIdle == true { #expect(Microphone.isIdle == true) }
        print("[webrtc test] microphone idle before: \(String(describing: microphoneWasIdle)), during: \(String(describing: Microphone.isIdle))")

        await alice.stop()
        await bob.stop()
    }

    /// A call through a TURN server is tested in src/call-lab, which has one.
    @Test(.timeLimit(.minutes(1)))
    func aLinkThroughTurnAloneTellsNoAddressOfTheDevice() async throws {
        var options = Self.options
        options.turnOnly = true
        options.gatheringTimeout = .seconds(1)
        let alice = WebRTCCallEngine(options: options)
        try await alice.start()
        #expect(try await !alice.offer(link: "to-bob").contains("a=candidate:"))
        #expect(await alice.route(link: "to-bob") == nil)
        await alice.stop()
    }

    /// WebRTC asks for sound only while a link is open, so the sound for the last who goes would be
    /// cut. The engines have no audio device, so the test reads the state of the sound, and what the
    /// other end gets.
    @Test(.timeLimit(.minutes(1)))
    func theLastLinkClosesOnceASoundHasEnded() async throws {
        var options = Self.options
        options.audio = .made { for index in $0.indices { $0[index] = .random(in: -3000...3000) } }
        options.sound.gate.send(.everything)
        let chimes = options.sound.chimes
        let alice = WebRTCCallEngine(options: options)
        let bob = WebRTCCallEngine(options: Self.options)
        try await alice.start()
        try await bob.start()
        try await Self.link(alice, "to-bob", bob, "to-alice")
        #expect(await until { await (bob.sound(link: "to-alice")?.loudness ?? 127) < 127 })

        // One that nobody took up would wait for 500 ms.
        var start = ContinuousClock.now
        chimes.play(.keyDown)
        #expect(await until { !chimes.isSounding() })
        #expect(ContinuousClock.now - start < .milliseconds(400))

        // The microphone is off the last link at once, which goes on with silence while the sound plays.
        start = .now
        chimes.play(.went)
        let closing = Task {
            await alice.close(link: "to-bob")
            return ContinuousClock.now
        }
        #expect(await until { await bob.sound(link: "to-alice")?.loudness == 127 })
        // The 300 ms of the sound, and what the speaker holds.
        #expect(await closing.value - start >= .milliseconds(350))
        #expect(!chimes.isSounding())

        // Such a link still plays: a short sound is through long before the 500 ms a close waits at most.
        try await Self.link(alice, "again", bob, "again")
        start = .now
        chimes.play(.keyDown)
        await alice.close(link: "again")
        let taken = ContinuousClock.now - start
        #expect(taken >= .milliseconds(150) && taken < .milliseconds(400))

        // `stop` waits for nothing, also while a link waits for a sound.
        try await Self.link(alice, "last", bob, "last")
        chimes.play(.came)
        let last = Task { await alice.close(link: "last") }
        #expect(await until { await alice.openLinks.isEmpty })
        start = .now
        await alice.stop()
        #expect(ContinuousClock.now - start < .milliseconds(250))
        #expect(!chimes.isSounding())
        await last.value
        await bob.stop()
    }

    /// What a host's silencing of a guest rests on: a link's sound stops being played, and the
    /// link stays. The engines have no audio device, so the test reads the switch and the
    /// packets, and hears nothing.
    @Test(.timeLimit(.minutes(1)))
    func aLinkStopsPlayingAndStays() async throws {
        let alice = WebRTCCallEngine(options: Self.options)
        let bob = WebRTCCallEngine(options: Self.options)
        let aliceStates = States(await alice.updates())
        try await alice.start()
        try await bob.start()
        let offer = try await alice.offer(link: "to-bob")
        let answer = try await bob.answer(link: "to-alice", offer: offer)
        try await alice.accept(answer: answer, link: "to-bob")
        #expect(await until { await aliceStates.last("to-bob") == .connected })
        #expect(await alice.isPlaying(link: "to-bob") == true)
        #expect(await bob.isPlaying(link: "to-alice") == true)

        await alice.setPlaying(false, link: "to-bob")
        #expect(await alice.isPlaying(link: "to-bob") == false)
        #expect(await bob.isPlaying(link: "to-alice") == true)
        let before = await alice.audioCounters(link: "to-bob")?.packetsReceived ?? 0
        #expect(await until { await (alice.audioCounters(link: "to-bob")?.packetsReceived ?? 0) > before + 20 })
        #expect(await aliceStates.last("to-bob") == .connected)

        await alice.setPlaying(true, link: "to-bob")
        #expect(await alice.isPlaying(link: "to-bob") == true)
        await alice.setPlaying(false, link: "no such link")
        #expect(await alice.isPlaying(link: "no such link") == nil)
        await alice.stop()
        await bob.stop()
    }

    /// That WebRTC hands the microphone's sound on in pieces the speech detector takes: any others
    /// would leave the person silent.
    @Test(.timeLimit(.minutes(1)))
    func speechOpensTheGateInACall() async throws {
        var options = Self.options
        let at = Mutex(0)
        options.audio = .made { samples in
            let start = at.withLock { now in
                defer { now += samples.count }
                return now
            }
            for index in samples.indices { samples[index] = Int16(TalkGateTests.voice(start + index) / 2) }
        }
        let gate = options.sound.gate
        gate.send(.speech)
        let alice = WebRTCCallEngine(options: options)
        let bob = WebRTCCallEngine(options: Self.options)
        try await alice.start()
        try await bob.start()
        let offer = try await alice.offer(link: "to-bob")
        try await alice.accept(answer: try await bob.answer(link: "to-alice", offer: offer), link: "to-bob")
        #expect(await until { gate.reading?.isOpen == true })
        await alice.stop()
        await bob.stop()
    }

    /// Made-up sound in place of the microphone's, through the gate, over a link and to the other
    /// engine, which has no audio device and plays it to nobody. What it played is told by its
    /// energy.
    @Test(.timeLimit(.minutes(1)))
    func theGateAndTheVolumeSayWhatTheOtherHears() async throws {
        var options = Self.options
        let at = Mutex(0)
        options.audio = .made { samples in
            let start = at.withLock { now in
                defer { now += samples.count }
                return now
            }
            for index in samples.indices {
                samples[index] = Int16(3000 * sin(Float((start + index) % 480) * 4 * 2 * .pi / 480))
            }
        }
        let alice = WebRTCCallEngine(options: options)
        let bob = WebRTCCallEngine(options: Self.options)
        let gate = options.sound.gate
        gate.send(.whileHeld(releaseDelay: 0))
        #expect(gate.reading == nil)
        let bobStates = States(await bob.updates())
        try await alice.start()
        try await bob.start()
        let offer = try await alice.offer(link: "to-bob")
        let answer = try await bob.answer(link: "to-alice", offer: offer)
        try await alice.accept(answer: answer, link: "to-bob")
        #expect(await until { await bobStates.last("to-alice") == .connected })
        #expect(await until { await (bob.audioCounters(link: "to-alice")?.packetsReceived ?? 0) > 20 })

        /// The energy the other played and the packets it got in half a second, once what was on
        /// its way before has been played.
        func heard() async throws -> (energy: Double, packets: Int) {
            try await Task.sleep(for: .milliseconds(400))
            let before = try #require(await bob.audioCounters(link: "to-alice"))
            try await Task.sleep(for: .milliseconds(500))
            let after = try #require(await bob.audioCounters(link: "to-alice"))
            return (after.energyPlayed - before.energyPlayed, after.packetsReceived - before.packetsReceived)
        }

        let closed = try await heard()
        #expect(closed.energy < 1e-5)
        // Silence, not nothing: the link goes on.
        #expect(closed.packets > 15)
        #expect(gate.reading?.isOpen == false)
        #expect((gate.reading?.loudness ?? 0) < 40)

        gate.setHeld(true)
        let normal = try await heard()
        #expect(normal.energy > 1e-3)
        #expect(gate.reading?.isOpen == true)
        await bob.setVolume(200, link: "to-alice")
        let loud = try await heard()
        #expect((3...5).contains(loud.energy / normal.energy))
        await bob.setVolume(0, link: "to-alice")
        #expect(try await heard().energy < 1e-5)

        // Silenced by a host and heard again, the volume is what it was.
        await bob.setVolume(200, link: "to-alice")
        await bob.setPlaying(false, link: "to-alice")
        #expect(try await heard().energy < 1e-5)
        await bob.setPlaying(true, link: "to-alice")
        #expect((3...5).contains(try await heard().energy / normal.energy))

        // The energy of a level of 24 is 10 to the power of -2.4.
        #expect(await bob.sound(link: "to-alice")?.loudness == 24)

        // Muted, nothing goes out at all, and the checks of the connection go on.
        options.sound.use(CallHearing(isMuted: true))
        var muted = try await heard()
        // On a busy computer what was on its way takes longer.
        for _ in 0..<3 where muted.energy >= 1e-5 || muted.packets > 0 { muted = try await heard() }
        #expect(muted.energy < 1e-5 && muted.packets == 0)
        #expect(gate.reading == nil)
        let signs = await bob.sound(link: "to-alice")?.signs ?? 0
        #expect(await until { await (bob.sound(link: "to-alice")?.signs ?? 0) > signs })
        #expect(await bobStates.last("to-alice") == .connected)
        options.sound.use(CallHearing())
        #expect(await until { gate.reading != nil })
        let again = try await heard()
        #expect((3...5).contains(again.energy / normal.energy) && again.packets > 15)
        #expect(await bob.sound(link: "no such link") == nil)
        print("[webrtc test] energy with the key up \(closed.energy), held \(normal.energy), at 200 percent \(loud.energy)")
        await alice.stop()
        await bob.stop()
        #expect(gate.reading == nil)
    }

    /// Muted before the call, a device sends nothing from the first moment, and neither end's sound
    /// is played to a person who is deafened, on a link opened later too.
    @Test(.timeLimit(.minutes(1)))
    func aPersonMayBeMutedAndDeafenedBeforeTheyJoin() async throws {
        let mine = Self.options
        mine.sound.use(CallHearing(isMuted: true, isSilenced: true))
        let alice = WebRTCCallEngine(options: mine)
        let others = (0..<2).map { _ in
            var options = Self.options
            options.audio = .made { for index in $0.indices { $0[index] = .random(in: -3000...3000) } }
            options.sound.gate.send(.everything)
            return WebRTCCallEngine(options: options)
        }
        for engine in [alice] + others { try await engine.start() }
        // One link that Alice offers and one that she answers.
        let offer = try await alice.offer(link: "to-0")
        try await alice.accept(answer: try await others[0].answer(link: "to-alice", offer: offer), link: "to-0")
        let answer = try await alice.answer(link: "to-1", offer: try await others[1].offer(link: "to-alice"))
        try await others[1].accept(answer: answer, link: "to-alice")
        for link in ["to-0", "to-1"] {
            #expect(await until { await (alice.audioCounters(link: link)?.packetsReceived ?? 0) > 50 })
            #expect(await alice.isPlaying(link: link) == false)
            let counted = try #require(await alice.audioCounters(link: link))
            #expect(counted.packetsSent == 0 && counted.energyPlayed < 1e-5)
        }
        for other in others { #expect(await other.sound(link: "to-alice")?.packets == 0) }
        // The microphone is opened with the first sound that goes out.
        #expect(await others[0].isRecording)
        #expect(await alice.isRecording == false)

        // What a host silenced stays so when the person hears again.
        await alice.setPlaying(false, link: "to-0")
        await alice.setPlaying(true, link: "to-1")
        #expect(await alice.isPlaying(link: "to-1") == false)
        mine.sound.use(CallHearing())
        #expect(await until { await (alice.audioCounters(link: "to-1")?.energyPlayed ?? 0) > 1e-3 })
        #expect(await alice.isPlaying(link: "to-0") == false)
        #expect(try #require(await alice.audioCounters(link: "to-0")).energyPlayed < 1e-5)
        for other in others { #expect(await until { await (other.sound(link: "to-alice")?.packets ?? 0) > 20 }) }
        #expect(await alice.isRecording)
        mine.sound.use(CallHearing(isMuted: true))
        #expect(await until { await alice.isRecording == false })
        for engine in [alice] + others { await engine.stop() }
    }

    /// The engines have no audio device, so no microphone's sound is processed for real: the test
    /// reads what WebRTC names as at work on an open link.
    @Test(.timeLimit(.minutes(1)))
    func noiseSuppressionIsSwitchedInACallAndBeforeIt() async throws {
        var options = Self.options
        options.audio = .made { for index in $0.indices { $0[index] = .random(in: -3000...3000) } }
        options.sound.gate.send(.everything)
        let sound = options.sound
        let bob = WebRTCCallEngine(options: Self.options)
        try await bob.start()
        /// An engine of this device that has a link to Bob.
        func join(_ link: String) async throws -> WebRTCCallEngine {
            let engine = WebRTCCallEngine(options: options)
            try await engine.start()
            try await Self.link(engine, link, bob, link)
            return engine
        }
        /// Whether Bob goes on playing sound, once what was on its way before has been played.
        func isHeard(_ link: String) async throws -> Bool {
            try await Task.sleep(for: .milliseconds(400))
            let before = await bob.audioCounters(link: link)?.energyPlayed ?? 0
            return await until { await (bob.audioCounters(link: link)?.energyPlayed ?? 0) > before + 1e-3 }
        }
        // Echo cancellation, noise suppression, gain control and high-pass filter.
        let off: [WebRTCCallEngine.Processor] = [.webRTC, .nobody, .webRTC, .webRTC]

        let alice = try await join("first")
        let on = await alice.processors
        // A simulator may have none of the system's processing.
        #if !targetEnvironment(simulator)
        #expect(on == [.system, .system, .system, .webRTC])
        #endif
        sound.use(CallHearing(suppressesNoise: false))
        #expect(await until { await alice.processors == off })
        #expect(try await isHeard("first"))
        sound.use(CallHearing())
        #expect(await until { await alice.processors == on })
        #expect(try await isHeard("first"))
        await alice.stop()

        sound.use(CallHearing(suppressesNoise: false))
        let later = try await join("second")
        #expect(await later.processors == off)
        #expect(try await isHeard("second"))
        await later.stop()
        await bob.stop()
    }

    /// Told by the size of the packets: WebRTC's statistics name Opus either way.
    @Test(.timeLimit(.minutes(1)))
    func eachSoundPacketCarriesTheOneBeforeItToo() async throws {
        /// The bytes in a packet of made-up noise that the first of two engines sends the other.
        func size(_ rewrite: (String) -> String = { $0 }) async throws -> Double {
            var options = Self.options
            options.audio = .made { for index in $0.indices { $0[index] = .random(in: -3000...3000) } }
            options.sound.gate.send(.everything)
            let alice = WebRTCCallEngine(options: options)
            let bob = WebRTCCallEngine(options: Self.options)
            for engine in [alice, bob] { try await engine.start() }
            let (offer, answer) = try await Self.link(
                alice, "to-bob", bob, "to-alice", offer: rewrite, answer: rewrite)
            // Its own descriptions name Opus first, so another app goes on sending what it did.
            for description in [offer, answer] { #expect(description.contains("SAVPF 111 ")) }
            #expect(await until { await (alice.audioCounters(link: "to-bob")?.packetsSent ?? 0) > 100 })
            let counted = try #require(await alice.audioCounters(link: "to-bob"))
            for engine in [alice, bob] { await engine.stop() }
            return Double(counted.bytesSent) / Double(counted.packetsSent)
        }
        let double = try await size()
        // An end that does not name the format gets single ones.
        let single = try await size {
            $0.replacingOccurrences(of: "SAVPF 111 63 ", with: "SAVPF 111 ")
                .replacingOccurrences(of: "a=rtpmap:63 red/48000/2\r\n", with: "")
                .replacingOccurrences(of: "a=fmtp:63 111/111\r\n", with: "")
        }
        print("[webrtc test] a sound packet has \(double) bytes with the one before it, \(single) alone")
        #expect(double > 1.7 * single)
    }

    @Test func onlyTheAudioSectionsFormatsAreMoved() throws {
        let sdp = """
            v=0
            m=video 9 UDP/TLS/RTP/SAVPF 96 63
            a=rtpmap:63 red/90000
            m=audio 9 UDP/TLS/RTP/SAVPF 111 9 63
            a=rtpmap:111 opus/48000/2
            a=rtpmap:63 RED/48000/2
            a=fmtp:63 111/111

            """
        for end in ["\n", "\r\n"] {
            let lines = sdp.replacingOccurrences(of: "\n", with: end)
            #expect(
                try WebRTCCallEngine.received(lines) == lines.replacingOccurrences(of: "SAVPF 111 9 63", with: "SAVPF 63 111 9"))
        }
    }

    /// What the design rests on: a device only links to the holder of the certificate whose
    /// fingerprint came in the description it was given. Alice gets a forged answer, then Bob a
    /// forged offer.
    @Test(.timeLimit(.minutes(2)), arguments: [true, false])
    func aLinkNeverConnectsToACertificateItsDescriptionDoesNotName(forgedAnswer: Bool) async throws {
        let alice = WebRTCCallEngine(options: Self.options)
        let bob = WebRTCCallEngine(options: Self.options)
        let aliceStates = States(await alice.updates())
        let bobStates = States(await bob.updates())
        try await alice.start()
        try await bob.start()

        let offer = try await alice.offer(link: "to-bob")
        let answer = try await bob.answer(
            link: "to-alice", offer: forgedAnswer ? offer : try Self.withAnotherFingerprint(offer))
        try await alice.accept(answer: forgedAnswer ? try Self.withAnotherFingerprint(answer) : answer, link: "to-bob")

        let deceived = forgedAnswer ? (alice, aliceStates, "to-bob") : (bob, bobStates, "to-alice")
        let other = forgedAnswer ? (bob, bobStates, "to-alice") : (alice, aliceStates, "to-bob")
        #expect(await until(seconds: 40) { await deceived.1.last(deceived.2) == .failed })
        #expect(await deceived.1.all(deceived.2).contains(.connected) == false)
        #expect(await deceived.0.audioCounters(link: deceived.2)?.packetsReceived == 0)
        // The other device checked a true description, so it may get as far as connected
        // before the refusal reaches it. It does not stay there and hears nothing.
        #expect(await until(seconds: 40) { await other.1.last(other.2) != .connected })
        #expect(await other.0.audioCounters(link: other.2)?.packetsReceived == 0)
        print("[webrtc test] forged \(forgedAnswer ? "answer" : "offer"): deceived device \(await deceived.1.all(deceived.2)), other device \(await other.1.all(other.2))")

        await alice.stop()
        await bob.stop()
    }

    /// Three accounts, each with the room's model over a real engine, the group a table in
    /// memory. All join at the same moment, so offers cross, and every device still ends up
    /// linked to both others.
    @MainActor
    @Test(.timeLimit(.minutes(2)))
    func threeDevicesFormAMesh() async throws {
        let hub = FakeGroupHub()
        let names = ["alice", "bob", "carol"]
        var made: [VoiceRoomModel] = []
        var observing: [Task<Void, Never>] = []
        for name in names {
            let service = FakeChatService()
            await service.set(members: names, ofGroup: "group")
            await service.set(hub: hub)
            await hub.add(service, for: name)
            let engine = WebRTCCallEngine(options: Self.options)
            let model = VoiceRoomModel(account: .test(name), service: service, engine: engine)
            observing.append(Task { await model.observe() })
            #expect(await eventually { await service.openEventFeeds == 1 })
            made.append(model)
        }
        let rooms = made

        await withTaskGroup(of: Void.self) { group in
            for room in rooms { group.addTask { await room.join(groupID: "group") } }
        }
        #expect(rooms.allSatisfy { $0.joinedGroupID == "group" })
        for room in rooms {
            #expect(await until { await room.participants.map(\.link) == [.connected, .connected] })
            #expect(Set(room.participants.map(\.id.accountID)) == Set(names).subtracting([room.account.id]))
        }

        await rooms[2].leave()
        #expect(await until {
            let left = await (rooms[0].participants.count, rooms[1].participants.count)
            return left == (1, 1)
        })
        #expect(rooms[0].participants.map(\.link) == [.connected])

        for room in rooms { await room.leave() }
        observing.forEach { $0.cancel() }
    }

    /// The rules of src/docs/design.md for a share: the video section is in every description
    /// from the start, and a share begins and ends on it with no new offer or answer.
    @Test(.timeLimit(.minutes(1)))
    func aShareReachesTheOtherDeviceWithoutANewOfferAndStops() async throws {
        let screen = GeneratedScreenSource(.moving)
        let alice = WebRTCCallEngine(options: Self.options(screen: screen))
        let bob = WebRTCCallEngine(options: Self.options)
        #expect(alice.canShareScreen)
        #expect(!bob.canShareScreen)
        let aliceScreens = Screens(await alice.screenUpdates())
        let bobScreens = Screens(await bob.screenUpdates())
        try await alice.start()
        try await bob.start()

        let (offer, answer) = try await Self.link(alice, "to-bob", bob, "to-alice")
        for description in [offer, answer] {
            #expect(description.utf8.count <= CallSignal.maxDescriptionBytes)
            let video = try #require(description.components(separatedBy: "m=video").dropFirst().first)
            #expect(video.contains("a=sendrecv"))
            let codecs = try Self.videoFormats(of: description).map(\.name)
            #expect(codecs.first == "H264")
            #expect(codecs.contains("VP8"))
            #expect(Set(codecs).isSubset(of: ["H264", "VP8", "rtx", "red", "ulpfec"]))
            print("[webrtc test] video codecs: \(codecs)")
        }
        print("[webrtc test] with a video section: offer \(offer.utf8.count) bytes, answer \(answer.utf8.count) bytes")
        #expect(await until { await (bob.audioCounters(link: "to-alice")?.packetsReceived ?? 0) > 20 })
        #expect(await bobScreens.all.isEmpty)
        #expect(try await bob.startScreenShare() == false)

        #expect(try await alice.startScreenShare())
        #expect(await until { await bobScreens.all == [.screen(link: "to-alice", isOn: true)] })
        let picture = try #require(await Self.first(of: await bob.screenFrames(link: "to-alice")))
        #expect(picture.width == GeneratedScreenSource.width)
        #expect(picture.height == GeneratedScreenSource.height)
        print("[webrtc test] received a picture of \(picture.width) x \(picture.height), pixel format \(Self.fourCharacters(CVPixelBufferGetPixelFormatType(picture.pixelBuffer)))")

        await alice.stopScreenShare()
        #expect(await until { await bobScreens.all.last == .screen(link: "to-alice", isOn: false) })
        #expect(await screen.stopCount == 1)
        #expect(await aliceScreens.all.isEmpty)

        // The same link carries a second share.
        #expect(try await alice.startScreenShare())
        #expect(await until { await bobScreens.all.last == .screen(link: "to-alice", isOn: true) })
        let pictures = await bob.screenFrames(link: "to-alice")
        await bob.close(link: "to-alice")
        #expect(await until { await bobScreens.all.last == .screen(link: "to-alice", isOn: false) })
        var left = 0
        for await _ in pictures { left += 1 }
        #expect(left <= 1)

        await alice.stop()
        await bob.stop()
        #expect(await screen.stopCount == 2)
    }

    @Test(.timeLimit(.minutes(1)))
    func aLinkOpenedOrAnsweredWhileSharingCarriesTheScreen() async throws {
        let alice = WebRTCCallEngine(options: Self.options(screen: GeneratedScreenSource(.moving)))
        let bob = WebRTCCallEngine(options: Self.options)
        let carol = WebRTCCallEngine(options: Self.options)
        let bobScreens = Screens(await bob.screenUpdates())
        let carolScreens = Screens(await carol.screenUpdates())
        for engine in [alice, bob, carol] { try await engine.start() }
        #expect(try await alice.startScreenShare())

        try await Self.link(alice, "to-bob", bob, "to-alice")
        #expect(await until { await bobScreens.all == [.screen(link: "to-alice", isOn: true)] })
        try await Self.link(carol, "to-alice", alice, "to-carol")
        #expect(await until { await carolScreens.all == [.screen(link: "to-alice", isOn: true)] })
        let picture = try #require(await Self.first(of: await carol.screenFrames(link: "to-alice")))
        #expect(picture.width == GeneratedScreenSource.width)

        for engine in [alice, bob, carol] { await engine.stop() }
    }

    /// At the app's own timings and a full screen's size, where a still screen's pictures
    /// were once dropped by the encoder for longer than a screen may go without one.
    @Test(.timeLimit(.minutes(1)))
    func aScreenThatStandsStillStaysOn() async throws {
        var sharing = Self.options(screen: GeneratedScreenSource(.still, width: 1920, height: 1080))
        sharing.screenRefresh = .seconds(1)
        var watching = Self.options
        watching.screenTimeout = .seconds(3)
        let alice = WebRTCCallEngine(options: sharing)
        let bob = WebRTCCallEngine(options: watching)
        let bobScreens = Screens(await bob.screenUpdates())
        try await alice.start()
        try await bob.start()
        try await Self.link(alice, "to-bob", bob, "to-alice")
        #expect(try await alice.startScreenShare())
        #expect(await until { await bobScreens.all == [.screen(link: "to-alice", isOn: true)] })

        let start = ContinuousClock.now
        let drawing = Task {
            var times: [Duration] = []
            var size = (0, 0)
            for await picture in await bob.screenFrames(link: "to-alice") {
                times.append(ContinuousClock.now - start)
                size = (picture.width, picture.height)
            }
            return (times, size)
        }
        try await Task.sleep(for: .seconds(9))
        #expect(await bobScreens.all == [.screen(link: "to-alice", isOn: true)])
        await alice.stop()
        await bob.stop()
        let (times, size) = await drawing.value
        #expect(size == (1920, 1080))
        let gaps = zip(times.dropFirst(), times).map { $0 - $1 }
        #expect((gaps.max() ?? .seconds(9)) < .seconds(2.5))
        #expect((times.last ?? .zero) > .seconds(7.5))
        print("[webrtc test] one picture from the source, \(times.count) drawn at the other device in 9 seconds, longest wait \(gaps.max() ?? .zero)")
    }

    @Test(.timeLimit(.minutes(1)))
    func aShareEndsWhenItsSourceDoes() async throws {
        let screen = GeneratedScreenSource(.ending(after: 10))
        let alice = WebRTCCallEngine(options: Self.options(screen: screen))
        let bob = WebRTCCallEngine(options: Self.options)
        let aliceScreens = Screens(await alice.screenUpdates())
        let bobScreens = Screens(await bob.screenUpdates())
        try await alice.start()
        try await bob.start()
        try await Self.link(alice, "to-bob", bob, "to-alice")

        #expect(try await alice.startScreenShare())
        #expect(await until { await aliceScreens.all == [.shareEnded] })
        #expect(await screen.stopCount == 1)
        #expect(await until {
            await bobScreens.all == [.screen(link: "to-alice", isOn: true), .screen(link: "to-alice", isOn: false)]
        })

        #expect(try await alice.startScreenShare())
        #expect(await until { await aliceScreens.all == [.shareEnded, .shareEnded] })
        await alice.stop()
        await bob.stop()
    }

    @Test(.timeLimit(.minutes(1)))
    func nothingPickedSharesNothing() async throws {
        let screen = GeneratedScreenSource(.nothingPicked)
        let alice = WebRTCCallEngine(options: Self.options(screen: screen))
        #expect(try await alice.startScreenShare() == false)
        #expect(await screen.startCount == 0)
        try await alice.start()
        #expect(try await alice.startScreenShare() == false)
        #expect(await screen.startCount == 1)
        await alice.stop()
        #expect(await screen.stopCount == 0)
    }

    @Test(.timeLimit(.minutes(1)))
    func anOfferWithoutAVideoSectionLeavesTheLinkWithoutAScreen() async throws {
        let alice = WebRTCCallEngine(options: Self.options)
        let bob = WebRTCCallEngine(options: Self.options(screen: GeneratedScreenSource(.moving)))
        try await alice.start()
        try await bob.start()
        #expect(try await bob.startScreenShare())

        let offer = try await alice.offer(link: "to-bob")
        let audioOnly = try #require(offer.components(separatedBy: "m=video").first)
            .replacingOccurrences(of: "a=group:BUNDLE 0 1", with: "a=group:BUNDLE 0")
        #expect(audioOnly != offer)
        let answer = try await bob.answer(link: "to-alice", offer: audioOnly)
        #expect(answer.contains("m=audio"))
        #expect(!answer.contains("m=video"))
        var pictures = 0
        for await _ in await bob.screenFrames(link: "to-alice") { pictures += 1 }
        #expect(pictures == 0)

        await alice.stop()
        await bob.stop()
    }

    /// Offered one way, WebRTC would receive on a second track that nothing switches: a changed app
    /// would be heard by a person who deafened.
    @Test(.timeLimit(.minutes(1)), arguments: ["a=sendonly", "a=inactive"])
    func audioOfferedOneWayStaysUnderTheSwitch(direction: String) async throws {
        let alice = WebRTCCallEngine(options: Self.options)
        let bob = WebRTCCallEngine(options: Self.options)
        try await alice.start()
        try await bob.start()
        let offer = try await alice.offer(link: "to-bob")
        let audio = try #require(offer.range(of: "m=audio"))
        let end = offer.range(of: "\nm=", range: audio.upperBound..<offer.endIndex)?.lowerBound ?? offer.endIndex
        var changed = offer
        changed.replaceSubrange(
            audio.lowerBound..<end,
            with: offer[audio.lowerBound..<end].replacingOccurrences(of: "a=sendrecv", with: direction))
        #expect(changed != offer)
        _ = try await bob.answer(link: "to-alice", offer: changed)
        #expect(await bob.audioSections(link: "to-alice") == 1)
        await bob.setPlaying(false, link: "to-alice")
        #expect(await bob.isPlaying(link: "to-alice") == false)
        await alice.stop()
        await bob.stop()
    }

    @Test func audioIsTakenAsOpenBothWays() throws {
        let text = { (lines: [String]) in lines.joined(separator: "\r\n") + "\r\n" }
        let head = ["v=0", "s=-"]
        let audio = ["m=audio 9 UDP/TLS/RTP/SAVPF 111", "a=rtpmap:111 opus/48000/2"]
        let video = ["m=video 9 UDP/TLS/RTP/SAVPF 96", "a=sendonly"]
        for direction in ["a=sendonly", "a=inactive"] {
            #expect(
                try WebRTCCallEngine.received(text(head + [direction] + audio + [direction] + video))
                    == text(head + ["a=sendrecv"] + audio + ["a=sendrecv"] + video))
        }
        #expect(
            try WebRTCCallEngine.received(text(head + audio + ["a=recvonly"]))
                == text(head + audio + ["a=recvonly"]))
    }

    /// Leaving takes an unanswered picker away.
    @Test(.timeLimit(.minutes(1)))
    func stoppingTakesThePickerAway() async throws {
        let source = GeneratedScreenSource(.unanswered)
        let engine = WebRTCCallEngine(options: Self.options(screen: source))
        try await engine.start()
        let sharing = Task { try await engine.startScreenShare() }
        while await !source.isPicking { try await Task.sleep(for: .milliseconds(5)) }
        await engine.stop()
        #expect(try await sharing.value == false)
    }

    /// The switch that silences a guest is on the link's one audio track.
    @Test func aDescriptionIsTakenWithOneAudioSectionAndNoNamedStreams() throws {
        let video = [
            "m=video 9 UDP/TLS/RTP/SAVPF 96", "a=mid:1", "a=ssrc-group:FID 3 4", "a=ssrc:3 cname:v", "a=ssrc:4 cname:v",
        ]
        let audio = ["m=audio 9 UDP/TLS/RTP/SAVPF 111", "a=mid:0", "a=rtpmap:111 opus/48000/2"]
        let named = ["a=ssrc-group:FID 1 2", "a=ssrc:1 cname:a", "a=ssrc:2 msid:b c"]
        let head = ["v=0", "s=-", "a=group:BUNDLE 0 1"]
        for end in ["\r\n", "\n"] {
            let text = { (lines: [String]) in lines.joined(separator: end) + end }
            #expect(try WebRTCCallEngine.received(text(head + audio + named + video)) == text(head + audio + video))
            #expect(try WebRTCCallEngine.received(text(head + video + audio + named)) == text(head + video + audio))
            #expect(try WebRTCCallEngine.received(text(head + video)) == text(head + video))
            #expect(throws: KannuError.self) { try WebRTCCallEngine.received(text(head + audio + video + audio)) }
        }
        // A carriage return alone ends no line, and Swift takes one with its line feed for one character.
        let hidden = (head + audio).joined(separator: "\r\n") + "\r\na=x\ra=y\na=ssrc:1 cname:a\r\n"
        #expect(
            try WebRTCCallEngine.received(hidden) == (head + audio).joined(separator: "\r\n") + "\r\na=x\ra=y\n")
    }

    @Test(.timeLimit(.minutes(1)))
    func aDescriptionWithTwoAudioSectionsOpensNoLink() async throws {
        let alice = WebRTCCallEngine(options: Self.options)
        let bob = WebRTCCallEngine(options: Self.options)
        try await alice.start()
        try await bob.start()
        let offer = try await alice.offer(link: "to-bob")
        let doubled = try Self.withASecondAudioSection(offer)
        await #expect(throws: KannuError.other("a description with more than one audio section")) {
            try await bob.answer(link: "to-alice", offer: doubled)
        }
        #expect(await bob.openLinks.isEmpty)

        let answer = try await bob.answer(link: "to-alice", offer: offer)
        let doubledAnswer = try Self.withASecondAudioSection(answer)
        await #expect(throws: KannuError.other("a description with more than one audio section")) {
            try await alice.accept(answer: doubledAnswer, link: "to-bob")
        }
        try await alice.accept(answer: answer, link: "to-bob")
        await alice.stop()
        await bob.stop()
    }

    @Test func aSoftwareDecodersPictureBecomesAPixelBufferOfTwoPlanes() throws {
        let luma = (0..<24).map { UInt8(16 + $0) }
        let frame = try #require(
            WebRTCCallEngine.screenFrame(width: 6, height: 4, y: luma, u: [60, 61, 62, 63, 64, 65], v: [200, 201, 202, 203, 204, 205]))
        #expect(frame.width == 6)
        #expect(frame.height == 4)
        let buffer = frame.pixelBuffer
        #expect(CVPixelBufferGetPixelFormatType(buffer) == kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange)
        #expect(CVPixelBufferGetIOSurface(buffer) != nil)
        CVPixelBufferLockBaseAddress(buffer, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(buffer, .readOnly) }
        func rows(ofPlane plane: Int, width: Int, height: Int) throws -> [UInt8] {
            let base = try #require(CVPixelBufferGetBaseAddressOfPlane(buffer, plane)).assumingMemoryBound(to: UInt8.self)
            let stride = CVPixelBufferGetBytesPerRowOfPlane(buffer, plane)
            return (0..<height).flatMap { row in (0..<width).map { base[row * stride + $0] } }
        }
        #expect(try rows(ofPlane: 0, width: 6, height: 4) == luma)
        #expect(try rows(ofPlane: 1, width: 6, height: 2) == [60, 200, 61, 201, 62, 202, 63, 203, 64, 204, 65, 205])

        #expect(WebRTCCallEngine.screenFrame(width: 6, height: 4, y: luma, u: [60], v: [200]) == nil)
        let odd = try #require(
            WebRTCCallEngine.screenFrame(
                width: 5, height: 3, y: Array(luma.prefix(15)), u: [60, 61, 62, 63, 64, 65], v: [200, 201, 202, 203, 204, 205]))
        #expect((odd.width, odd.height) == (5, 3))
    }

    /// The order by which two Apple devices send each other H.264. It holds in an answer whatever
    /// the offer's order.
    @Test(.timeLimit(.minutes(1)))
    func anOfferAndAnAnswerListH264BeforeVP8() async throws {
        let alice = WebRTCCallEngine(options: Self.options)
        let bob = WebRTCCallEngine(options: Self.options)
        try await alice.start()
        try await bob.start()
        let offer = try await alice.offer(link: "to-bob")
        let vp8First = try Self.listing(["VP8", "H264"], in: offer)
        #expect(try Self.videoFormats(of: vp8First).first?.name == "VP8")
        for description in [
            offer, try await bob.answer(link: "to-alice", offer: offer),
            try await bob.answer(link: "to-alice", offer: vp8First),
        ] {
            let formats = try Self.videoFormats(of: description).map(\.name)
            let vp8 = try #require(formats.firstIndex(of: "VP8"))
            let h264 = try #require(formats.lastIndex(of: "H264"))
            #expect(formats.first == "H264")
            #expect(h264 < vp8)
        }
        let answer = try await bob.answer(link: "to-alice", offer: try Self.listing(Self.linuxFormats, in: offer))
        #expect(Set(try Self.videoFormats(of: answer).map(\.name)) == Set(Self.linuxFormats + ["rtx"]))
        await alice.stop()
        await bob.stop()
    }

    /// The watcher is this same engine with its description's list rewritten, so the list is
    /// Linux's and the rest of the description is not.
    @Test(
        .timeLimit(.minutes(1)),
        arguments: [WebRTCCallEngineTests.linuxFormats, ["VP8", "H264", "red", "ulpfec"]], [true, false])
    func aWatcherWhoseListStartsWithVP8GetsVP8(list: [String], watcherOffers: Bool) async throws {
        let alice = WebRTCCallEngine(options: Self.options(screen: GeneratedScreenSource(.moving)))
        let bob = WebRTCCallEngine(options: Self.options)
        try await alice.start()
        try await bob.start()
        let listed = { (sdp: String) in try Self.listing(list, in: sdp) }
        if watcherOffers {
            try await Self.link(bob, "to-alice", alice, "to-bob", offer: listed)
        } else {
            try await Self.link(alice, "to-bob", bob, "to-alice", answer: listed)
        }
        #expect(try await alice.startScreenShare())
        #expect(await until { await (bob.screenCounters(link: "to-alice")?.picturesReceived ?? 0) > 5 })
        #expect(await alice.screenCounters(link: "to-bob")?.formatSent == "VP8")
        #expect(await bob.screenCounters(link: "to-alice")?.formatReceived == "VP8")
        let picture = try #require(await Self.first(of: await bob.screenFrames(link: "to-alice")))
        #expect(picture.width == GeneratedScreenSource.width)
        #expect(picture.height == GeneratedScreenSource.height)
        await alice.stop()
        await bob.stop()
    }

    @Test(.timeLimit(.minutes(1)))
    func twoWatchersAtOnceGetTheFirstFormatOfTheirLists() async throws {
        let alice = WebRTCCallEngine(options: Self.options(screen: GeneratedScreenSource(.moving)))
        let bob = WebRTCCallEngine(options: Self.options)
        let carol = WebRTCCallEngine(options: Self.options)
        for engine in [alice, bob, carol] { try await engine.start() }
        try await Self.link(
            alice, "to-bob", bob, "to-alice", answer: { try Self.listing(Self.linuxFormats, in: $0) })
        try await Self.link(alice, "to-carol", carol, "to-alice")
        #expect(try await alice.startScreenShare())
        for (watcher, link, format) in [(bob, "to-bob", "VP8"), (carol, "to-carol", "H264")] {
            #expect(await until { await (watcher.screenCounters(link: "to-alice")?.picturesReceived ?? 0) > 5 })
            #expect(await alice.screenCounters(link: link)?.formatSent == format)
            #expect(await watcher.screenCounters(link: "to-alice")?.formatReceived == format)
        }
        // Bob's go on beside Carol's.
        let before = await bob.screenCounters(link: "to-alice")?.picturesReceived ?? 0
        #expect(await until { await (bob.screenCounters(link: "to-alice")?.picturesReceived ?? 0) > before + 5 })
        for engine in [alice, bob, carol] { await engine.stop() }
    }

    /// A VP8 picture has 14 bits for each side, so the encoder refuses a wider one. The app never
    /// sends one, see `ScreenCapture.size`.
    @Test(.timeLimit(.minutes(1)))
    func aScreenGoesOffWhileItsVP8EncoderFailsAndTheSharerIsNotTold() async throws {
        let screen = GeneratedScreenSource(.moving)
        let alice = WebRTCCallEngine(options: Self.options(screen: screen))
        let bob = WebRTCCallEngine(options: Self.options)
        let aliceScreens = Screens(await alice.screenUpdates())
        let bobScreens = Screens(await bob.screenUpdates())
        try await alice.start()
        try await bob.start()
        try await Self.link(
            alice, "to-bob", bob, "to-alice", answer: { try Self.listing(Self.linuxFormats, in: $0) })
        #expect(try await alice.startScreenShare())
        #expect(await until { await bobScreens.all == [.screen(link: "to-alice", isOn: true)] })

        await screen.resize(width: 16400, height: 16)
        #expect(await until { await bobScreens.all.last == .screen(link: "to-alice", isOn: false) })
        let sent = await alice.screenCounters(link: "to-bob")?.picturesSent
        let heard = await bob.audioCounters(link: "to-alice")?.packetsReceived ?? 0
        #expect(await until { await (bob.audioCounters(link: "to-alice")?.packetsReceived ?? 0) > heard + 20 })
        #expect(await alice.screenCounters(link: "to-bob")?.picturesSent == sent)
        #expect(await aliceScreens.all.isEmpty)
        #expect(await screen.stopCount == 0)

        // WebRTC tries the encoder again at the next size, with nothing done in the app.
        await screen.resize(width: GeneratedScreenSource.width, height: GeneratedScreenSource.height)
        #expect(await until { await bobScreens.all.last == .screen(link: "to-alice", isOn: true) })
        #expect(await alice.screenCounters(link: "to-bob")?.formatSent == "VP8")
        await alice.stop()
        await bob.stop()
    }

    /// WebRTC's own way out of a failing encoder, the next format of the watcher's list.
    @Test(.timeLimit(.minutes(1)))
    func aFailingVP8EncoderMovesAWatcherThatListsH264ToIt() async throws {
        let screen = GeneratedScreenSource(.moving)
        let alice = WebRTCCallEngine(options: Self.options(screen: screen))
        let bob = WebRTCCallEngine(options: Self.options)
        let aliceScreens = Screens(await alice.screenUpdates())
        try await alice.start()
        try await bob.start()
        try await Self.link(
            alice, "to-bob", bob, "to-alice", answer: { try Self.listing(["VP8", "H264"], in: $0) })
        #expect(try await alice.startScreenShare())
        #expect(await until { await (bob.screenCounters(link: "to-alice")?.picturesReceived ?? 0) > 5 })
        #expect(await bob.screenCounters(link: "to-alice")?.formatReceived == "VP8")

        await screen.resize(width: 16400, height: 16)
        #expect(await until { await alice.screenCounters(link: "to-bob")?.formatSent == "H264" })
        await screen.resize(width: GeneratedScreenSource.width, height: GeneratedScreenSource.height)
        let before = await bob.screenCounters(link: "to-alice")?.picturesReceived ?? 0
        #expect(await until { await (bob.screenCounters(link: "to-alice")?.picturesReceived ?? 0) > before + 5 })
        #expect(await bob.screenCounters(link: "to-alice")?.formatReceived == "H264")
        #expect(await aliceScreens.all.isEmpty)
        await alice.stop()
        await bob.stop()
    }

    @Test(.timeLimit(.minutes(1)))
    func everyLinkIsAskedToKeepAScreensRateAndSize() async throws {
        let alice = WebRTCCallEngine(options: Self.options(screen: GeneratedScreenSource(.moving)))
        let bob = WebRTCCallEngine(options: Self.options)
        let carol = WebRTCCallEngine(options: Self.options)
        for engine in [alice, bob, carol] { try await engine.start() }
        try await Self.link(alice, "to-bob", bob, "to-alice")
        try await Self.link(carol, "to-alice", alice, "to-carol")
        #expect(try await alice.startScreenShare())
        for link in ["to-bob", "to-carol"] {
            #expect(await until { await (alice.screenCounters(link: link)?.picturesSent ?? 0) > 0 })
            #expect(await alice.screenCounters(link: link)?.keepsRateAndSize == true)
        }
        for engine in [alice, bob, carol] { await engine.stop() }
    }

    /// What the engine's field trial is for: without it the same bytes left in 0.8 seconds.
    @Test(.timeLimit(.minutes(1)))
    func aPageIsSentNoFasterThanItsLinkAllows() async throws {
        let screen = GeneratedScreenSource(.still, width: 1920, height: 1080)
        let alice = WebRTCCallEngine(options: Self.options(screen: screen))
        let bob = WebRTCCallEngine(options: Self.options)
        try await alice.start()
        try await bob.start()
        try await Self.link(
            alice, "to-bob", bob, "to-alice",
            answer: { try Self.allowing(kilobits: 200, in: try Self.listing(Self.linuxFormats, in: $0)) })
        #expect(try await alice.startScreenShare())
        #expect(await until { await (alice.screenCounters(link: "to-bob")?.picturesSent ?? 0) > 0 })
        let start = ContinuousClock.now
        #expect(await until { await (alice.screenCounters(link: "to-bob")?.bytesSent ?? 0) > 50_000 })
        let taken = ContinuousClock.now - start
        #expect(taken > .seconds(2))
        print("[webrtc test] at 200 kbit/s the first 50,000 bytes of a page took \(taken)")
        await alice.stop()
        await bob.stop()
    }

    @Test func aCaptureIsAtMost1920PixelsOnItsLongerSide() {
        #expect(ScreenCapture.size(of: CGSize(width: 1512, height: 982), scale: 2) == (1920, 1246))
        #expect(ScreenCapture.size(of: CGSize(width: 1920, height: 1080), scale: 1) == (1920, 1080))
        #expect(ScreenCapture.size(of: CGSize(width: 800, height: 600), scale: 1) == (800, 600))
        #expect(ScreenCapture.size(of: CGSize(width: 500, height: 1200), scale: 2) == (800, 1920))
        #expect(ScreenCapture.size(of: CGSize(width: 301, height: 201), scale: 1) == (300, 200))
        #expect(ScreenCapture.size(of: .zero, scale: 2) == (2, 2))
    }

    /// Links two started engines and waits until both say so. Each gets the other's description
    /// as rewritten.
    @discardableResult
    static func link(
        _ offering: WebRTCCallEngine, _ offeringLink: String, _ answering: WebRTCCallEngine, _ answeringLink: String,
        offer rewrittenOffer: (String) throws -> String = { $0 },
        answer rewrittenAnswer: (String) throws -> String = { $0 }
    ) async throws -> (offer: String, answer: String) {
        let offer = try rewrittenOffer(try await offering.offer(link: offeringLink))
        let answer = try rewrittenAnswer(try await answering.answer(link: answeringLink, offer: offer))
        try await offering.accept(answer: answer, link: offeringLink)
        #expect(await until { await (offering.audioCounters(link: offeringLink)?.packetsReceived ?? 0) > 0 })
        #expect(await until { await (answering.audioCounters(link: answeringLink)?.packetsReceived ?? 0) > 0 })
        return (offer, answer)
    }

    /// The first picture of a stream, nil if none comes in ten seconds.
    static func first(of pictures: AsyncStream<ScreenFrame>) async -> ScreenFrame? {
        await withTaskGroup(of: ScreenFrame?.self) { group in
            group.addTask {
                for await picture in pictures { return picture }
                return nil
            }
            group.addTask {
                try? await Task.sleep(for: .seconds(10))
                return nil
            }
            defer { group.cancelAll() }
            return await group.next() ?? nil
        }
    }

    static func fourCharacters(_ code: OSType) -> String {
        String(bytes: [24, 16, 8, 0].map { UInt8(code >> $0 & 0xff) }, encoding: .ascii) ?? "\(code)"
    }

    /// What `preferScreenCodecs` of the Linux engine lists, apart from the rtx entries.
    static let linuxFormats = ["VP8", "red", "ulpfec"]

    /// The formats of a description's video section, the last one, in the order of its first
    /// line, by which a sharer picks.
    static func videoFormats(of sdp: String) throws -> [(payload: String, name: String)] {
        let lines = sdp[try #require(sdp.range(of: "m=video")).lowerBound...].components(separatedBy: "\r\n")
        return try lines[0].split(separator: " ").dropFirst(3).map { payload in
            let map = "a=rtpmap:\(payload) "
            let line = try #require(lines.first { $0.hasPrefix(map) })
            return (String(payload), String(line.dropFirst(map.count).prefix { $0 != "/" }))
        }
    }

    /// A description whose video section lists these formats alone and in this order, each before
    /// the rtx entry that resends it.
    static func listing(_ names: [String], in sdp: String) throws -> String {
        let start = try #require(sdp.range(of: "m=video")).lowerBound
        var lines = sdp[start...].components(separatedBy: "\r\n")
        let formats = try videoFormats(of: sdp)
        let listed = names.flatMap { name in formats.filter { $0.name == name }.map(\.payload) }
            .flatMap { payload in
                [payload] + formats.map(\.payload).filter { lines.contains("a=fmtp:\($0) apt=\(payload)") }
            }
        lines = lines.filter { line in
            guard ["a=rtpmap:", "a=fmtp:", "a=rtcp-fb:"].contains(where: { line.hasPrefix($0) }) else { return true }
            return listed.contains(String(line.drop { $0 != ":" }.dropFirst().prefix { $0 != " " }))
        }
        lines[0] = (lines[0].split(separator: " ").prefix(3).map(String.init) + listed).joined(separator: " ")
        return sdp[..<start] + lines.joined(separator: "\r\n")
    }

    /// A description that allows its video section so many kilobits a second.
    static func allowing(kilobits: Int, in sdp: String) throws -> String {
        let video = try #require(sdp.range(of: "m=video")).lowerBound
        let address = try #require(sdp.range(of: "c=IN", range: video..<sdp.endIndex)).lowerBound
        let end = try #require(sdp.range(of: "\r\n", range: address..<sdp.endIndex)).upperBound
        return sdp[..<end] + "b=AS:\(kilobits)\r\n" + sdp[end...]
    }

    /// The audio section again after the others, under a name of its own.
    static func withASecondAudioSection(_ sdp: String) throws -> String {
        let start = try #require(sdp.range(of: "m=audio")).lowerBound
        let end = try #require(sdp.range(of: "m=video")).lowerBound
        let second = sdp[start..<end].replacingOccurrences(of: "a=mid:0\r\n", with: "a=mid:2\r\n")
        return sdp.replacingOccurrences(of: "a=group:BUNDLE 0 1", with: "a=group:BUNDLE 0 1 2") + second
    }

    /// Flips one hex digit of the certificate fingerprint in a description.
    static func withAnotherFingerprint(_ sdp: String) throws -> String {
        let marker = "a=fingerprint:sha-256 "
        let start = try #require(sdp.range(of: marker)).upperBound
        var forged = sdp
        forged.replaceSubrange(start...start, with: sdp[start] == "0" ? "1" : "0")
        return forged
    }
}

private actor States {
    private var seen: [CallLinkUpdate] = []

    init(_ stream: AsyncStream<CallLinkUpdate>) {
        Task { await self.read(stream) }
    }

    private func read(_ stream: AsyncStream<CallLinkUpdate>) {
        Task {
            for await update in stream { self.append(update) }
        }
    }

    private func append(_ update: CallLinkUpdate) { seen.append(update) }

    func last(_ link: String) -> CallLinkState? { seen.last { $0.link == link }?.state }
    func all(_ link: String) -> [CallLinkState] { seen.filter { $0.link == link }.map(\.state) }
}

private actor Screens {
    private(set) var all: [CallScreenUpdate] = []

    init(_ stream: AsyncStream<CallScreenUpdate>) {
        Task { await self.read(stream) }
    }

    private func read(_ stream: AsyncStream<CallScreenUpdate>) {
        Task {
            for await update in stream { self.append(update) }
        }
    }

    private func append(_ update: CallScreenUpdate) { all.append(update) }
}

private func until(seconds: Int = 20, _ condition: @Sendable () async -> Bool) async -> Bool {
    let deadline = ContinuousClock.now.advanced(by: .seconds(seconds))
    while ContinuousClock.now < deadline {
        if await condition() { return true }
        try? await Task.sleep(for: .milliseconds(50))
    }
    return await condition()
}

private enum Microphone {
    /// Whether no process on this Mac has the default input device running. Nil where that
    /// cannot be asked.
    static var isIdle: Bool? {
        #if os(macOS)
        var device = AudioDeviceID(0)
        var size = UInt32(MemoryLayout<AudioDeviceID>.size)
        var address = AudioObjectPropertyAddress(
            mSelector: kAudioHardwarePropertyDefaultInputDevice, mScope: kAudioObjectPropertyScopeGlobal,
            mElement: kAudioObjectPropertyElementMain)
        guard
            AudioObjectGetPropertyData(AudioObjectID(kAudioObjectSystemObject), &address, 0, nil, &size, &device)
                == noErr, device != kAudioObjectUnknown
        else { return nil }
        var running = UInt32(0)
        size = UInt32(MemoryLayout<UInt32>.size)
        address.mSelector = kAudioDevicePropertyDeviceIsRunningSomewhere
        guard AudioObjectGetPropertyData(device, &address, 0, nil, &size, &running) == noErr else { return nil }
        return running == 0
        #else
        return nil
        #endif
    }
}
