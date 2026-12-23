import Foundation
import Testing

@testable import KannuCore

/// The keys, the code, the derivations and the events of a guest room, against values made
/// outside this code: BIP-340's own test vectors and Python's hashlib.
@Suite struct GuestRoomCryptoTests {
    /// Rows of bip-0340/test-vectors.csv in bitcoin/bips, as read on 2026-12-14: index, secret
    /// key, public key, aux_rand, message, signature, verification result, comment.
    static let vectors = [
        "0,0000000000000000000000000000000000000000000000000000000000000003,F9308A019258C31049344F85F89D5229B531C845836F99B08601F113BCE036F9,0000000000000000000000000000000000000000000000000000000000000000,0000000000000000000000000000000000000000000000000000000000000000,E907831F80848D1069A5371B402410364BDF1C5F8307B0084C55F1CE2DCA821525F66A4A85EA8B71E482A74F382D2CE5EBEEE8FDB2172F477DF4900D310536C0,TRUE,",
        "1,B7E151628AED2A6ABF7158809CF4F3C762E7160F38B4DA56A784D9045190CFEF,DFF1D77F2A671C5F36183726DB2341BE58FEAE1DA2DECED843240F7B502BA659,0000000000000000000000000000000000000000000000000000000000000001,243F6A8885A308D313198A2E03707344A4093822299F31D0082EFA98EC4E6C89,6896BD60EEAE296DB48A229FF71DFE071BDE413E6D43F917DC8DCF8C78DE33418906D11AC976ABCCB20B091292BFF4EA897EFCB639EA871CFA95F6DE339E4B0A,TRUE,",
        "3,0B432B2677937381AEF05BB02A66ECD012773062CF3FA2549E44F58ED2401710,25D1DFF95105F5253C4022F628A996AD3A0D95FBF21D468A1B33F8C160D8F517,FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF,FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF,7EB0509757E246F19449885651611CB965ECC1A187DD51B64FDA1EDC9637D5EC97582B9CB13DB3933705B32BA982AF5AF25FD78881EBB32771FC5922EFC66EA3,TRUE,test fails if msg is reduced modulo p or n",
        "5,,EEFDEA4CDB677750A420FEE807EACF21EB9898AE79B9768766E4FAA04A2D4A34,,243F6A8885A308D313198A2E03707344A4093822299F31D0082EFA98EC4E6C89,6CFF5C3BA86C69EA4B7376F31A9BCB4F74C1976089B2D9963DA2E5543E17776969E89B4C5564D00349106B8497785DD7D1D713A8AE82B32FA79D5F7FC407D39B,FALSE,public key not on the curve",
        "6,,DFF1D77F2A671C5F36183726DB2341BE58FEAE1DA2DECED843240F7B502BA659,,243F6A8885A308D313198A2E03707344A4093822299F31D0082EFA98EC4E6C89,FFF97BD5755EEEA420453A14355235D382F6472F8568A18B2F057A14602975563CC27944640AC607CD107AE10923D9EF7A73C643E166BE5EBEAFA34B1AC553E2,FALSE,has_even_y(R) is false",
        "8,,DFF1D77F2A671C5F36183726DB2341BE58FEAE1DA2DECED843240F7B502BA659,,243F6A8885A308D313198A2E03707344A4093822299F31D0082EFA98EC4E6C89,6CFF5C3BA86C69EA4B7376F31A9BCB4F74C1976089B2D9963DA2E5543E177769961764B3AA9B2FFCB6EF947B6887A226E8D7C93E00C5ED0C1834FF0D0C2E6DA6,FALSE,negated s value",
    ]

    @Test(arguments: vectors)
    func signaturesAreBIP340s(vector: String) throws {
        let fields = vector.split(separator: ",", omittingEmptySubsequences: false).map { $0.lowercased() }
        let publicKey = try #require(Data(hex: fields[2]))
        let message = try #require(Data(hex: fields[4]))
        let signature = try #require(Data(hex: fields[5]))
        #expect(GuestKey.isValid(signature: signature, over: message, publicKey: publicKey) == (fields[6] == "true"))
        guard !fields[1].isEmpty else { return }
        let key = try #require(GuestKey(secretHex: fields[1]))
        #expect(key.publicKey == fields[2])
        let auxiliaryRand = try #require(Data(hex: fields[3]))
        #expect(key.signature(over: message, auxiliaryRand: auxiliaryRand) == signature)
        // With fresh randomness the signature differs and still holds.
        let fresh = try #require(key.signature(over: message))
        #expect(fresh != signature)
        #expect(GuestKey.isValid(signature: fresh, over: message, publicKey: publicKey))
    }

    @Test func aKeyIsNotMadeFromAnythingElse() {
        #expect(GuestKey(secretHex: String(repeating: "0", count: 64)) == nil)
        #expect(GuestKey(secretHex: String(repeating: "f", count: 64)) == nil)
        #expect(GuestKey(secretHex: "03") == nil)
        #expect(GuestKey(secretHex: String(repeating: "0", count: 63) + "g") == nil)
        #expect(GuestKey() != GuestKey())
        #expect(GuestKey().publicKey.utf8.count == 64)
    }

    // Python 3, the room's key being the public key of vector 1:
    //   pub = bytes.fromhex("dff1d77f2a671c5f36183726db2341be58feae1da2deced843240f7b502ba659")
    //   d = hashlib.pbkdf2_hmac("sha256", pub, b"kannu guest room code v1", 1000, 32)
    //   bits = int.from_bytes(d, "big") >> 206
    //   code = "".join("0123456789abcdefghjkmnpqrstvwxyz"[(bits >> (45 - 5 * i)) & 31] for i in range(10))
    //   d = hashlib.pbkdf2_hmac("sha256", code.encode(), b"kannu guest room v1", 600000, 64)
    //   id, key = d[:32].hex(), d[32:].hex()
    static let roomKey = GuestKey(secretHex: "b7e151628aed2a6abf7158809cf4f3c762e7160f38b4da56a784d9045190cfef")!
    static let code = "8nkyge6kca"
    static let roomID = "1114d4970a98625f56cadbbd83d41a5f7c4f9d4286bf41df2b1e243bce758f7d"
    static let contentKey = "e32b4149dafa1381860ae67c4e3eccb62f9136e0da0c5bee65e8be7c4e6ee4e3"
    /// The same room as a host and as a guest have it, from Python's values, so that no test
    /// waits for 600000 rounds but the one that checks them.
    static let hosted = GuestRoom(
        code: GuestRoomCode(reading: code)!, id: roomID, contentKey: Data(hex: contentKey)!, key: roomKey)
    static let visited = GuestRoom(
        code: GuestRoomCode(reading: code)!, id: roomID, contentKey: Data(hex: contentKey)!, key: nil)
    /// The room's id with another room's content key, as someone without the code has it.
    static let elsewhere = GuestRoom(
        code: GuestRoomCode(reading: "f42snkvm9d")!, id: roomID,
        contentKey: Data(hex: "80abe5397fe85298d4ec67fe4b94ffa39c311a0bdb05aa04e6a1b7a0623d94d7")!, key: nil)
    /// The key of vector 0, a device in the tests below.
    static let device = GuestKey(secretHex: String(repeating: "0", count: 63) + "3")!
    static let now = Date(timeIntervalSince1970: 1_800_000_000)

    @Test func theCodeAndBothDerivationsAreWhatPythonMakes() async throws {
        #expect(GuestRoom.code(of: Self.roomKey).characters == Self.code)
        #expect(await GuestRoom.open(Self.hosted.code) == Self.visited)
        #expect(Self.hosted.isHosted && !Self.visited.isHosted)
        #expect(Self.hosted.link == "kaikille.github.io/kannu/#8nkyg-e6kca")

        // The same from the public key of vector 0.
        let other = GuestRoom.code(of: Self.device)
        #expect(other.characters == "f42snkvm9d")
        let clock = ContinuousClock()
        var room: GuestRoom?
        let took = await clock.measure { room = await GuestRoom.open(other) }
        print("[guest room test] the derivation of 600000 rounds took \(took)")
        #expect(room?.id == "2cd60c6975ad19acd17f5783f17151e957578792859be0f94f3f2c8038adea9e")
        #expect(room?.contentKey.hex == "80abe5397fe85298d4ec67fe4b94ffa39c311a0bdb05aa04e6a1b7a0623d94d7")

        #expect(await GuestRoom.open(Self.hosted.code, secretHex: Self.roomKey.secretHex) == Self.hosted)
        #expect(await GuestRoom.open(other, secretHex: Self.roomKey.secretHex) == nil)
        let made = await GuestRoom.make()
        #expect(made.isHosted)
        #expect(made.id != Self.roomID)
    }

    @Test func aCodeIsReadAsAPersonTypesIt() throws {
        #expect(GuestRoomCode(reading: "8nkyg-e6kca")?.characters == "8nkyge6kca")
        #expect(GuestRoomCode(reading: " 8NKYG E6KCA ")?.characters == "8nkyge6kca")
        #expect(GuestRoomCode(reading: "oOiIlL-0123")?.characters == "0011110123")
        #expect(GuestRoomCode(reading: "8nkyge6kca")?.shown == "8nkyg-e6kca")
        #expect(GuestRoomCode(reading: "8nkyge6kc") == nil)
        #expect(GuestRoomCode(reading: "8nkyge6kcaa") == nil)
        // The alphabet has no u.
        #expect(GuestRoomCode(reading: "8nkyge6kcu") == nil)
        #expect(GuestRoomCode(reading: "8nkyge6kc!") == nil)
        #expect(GuestRoomCode(reading: "") == nil)
    }

    @Test func aHostProvesThatItHoldsTheRoomsKey() throws {
        // Python: hashlib.sha256(b"kannu guest host v1" + bytes.fromhex(id) + bytes.fromhex(device)).hexdigest()
        #expect(
            GuestRoom.hostMessage(roomID: Self.roomID, device: Self.device.publicKey)?.hex
                == "5a5ee095d781f6e7b642f13c3ff5e992ef6ffafc1ac1c7d201000c1641a6e319")
        let proof = try #require(Self.hosted.hostProof(for: Self.device.publicKey))
        #expect(proof.key == Self.roomKey.publicKey)
        #expect(proof.sig.utf8.count == 128)
        // A guest checks the key against the code, a host against the key it has.
        #expect(Self.visited.isHost(proof, device: Self.device.publicKey))
        #expect(Self.hosted.isHost(proof, device: Self.device.publicKey))
        #expect(Self.visited.hostProof(for: Self.device.publicKey) == nil)

        // The proof of one device is none for another.
        #expect(!Self.visited.isHost(proof, device: Self.roomKey.publicKey))
        // A true signature by a key the code was not made from.
        let other = GuestKey()
        let message = try #require(GuestRoom.hostMessage(roomID: Self.roomID, device: Self.device.publicKey))
        let forged = GuestHostProof(key: other.publicKey, sig: try #require(other.signature(over: message)).hex)
        #expect(!Self.visited.isHost(forged, device: Self.device.publicKey))
        #expect(!Self.hosted.isHost(forged, device: Self.device.publicKey))
        // The room's key named over another key's signature.
        #expect(!Self.visited.isHost(GuestHostProof(key: proof.key, sig: forged.sig), device: Self.device.publicKey))
        #expect(!Self.visited.isHost(GuestHostProof(key: "zz", sig: proof.sig), device: Self.device.publicKey))
    }

    @Test func signalsSurviveTheirWayThroughAnEvent() throws {
        let proof = Self.hosted.hostProof(for: Self.device.publicKey)
        let other = Self.roomKey.publicKey
        let signals: [GuestSignal] = [
            .join(name: "Alice"), .leave, .offer(to: other, link: "00000000000000f1", sdp: "v=0\r\na=x\r\n"),
            .offer(to: other, link: "00000000000000f3", sdp: "v=0\r\n", name: "Bob"),
            .answer(to: other, link: "00000000000000f2", sdp: "v=0\r\n"),
            .answer(to: other, link: "00000000000000f4", sdp: "v=0\r\n", name: "Bob"), .remove(device: other),
            .mute(device: other, on: true, at: 1_800_000_000_123), .mute(device: other, on: false, at: 0),
            .mute(device: other, on: true, at: 9_007_199_254_740_991), .end,
        ]
        for signal in signals {
            for host in [proof, nil] {
                let event = try #require(signal.sealed(in: Self.hosted, by: Self.device, host: host, at: Self.now))
                #expect(event.kind == 24810)
                #expect(event.tags == [["h", Self.roomID]])
                #expect(event.pubkey == Self.device.publicKey)
                #expect(event.createdAt == 1_800_000_000)
                #expect(event.isSound(inRoom: Self.roomID))
                // A guest reads what a host wrote.
                let opened = try #require(GuestSignal.open(event, in: Self.visited))
                #expect(opened.signal == signal)
                #expect(opened.host == host)
            }
        }
    }

    @Test func anEventIsWrittenAsTheSpecHasIt() throws {
        let event = try #require(GuestSignal.join(name: "Alice").sealed(in: Self.hosted, by: Self.device, host: nil, at: Self.now))
        let sealed = try #require(Data(base64Encoded: event.content))
        // 12 bytes of nonce, the ciphertext as long as the plaintext, 16 bytes of tag.
        let device = try #require(Data(hex: event.pubkey))
        let plaintext = try #require(GuestRoomCrypto.open(sealed, key: Self.hosted.contentKey, associatedData: device))
        #expect(String(decoding: plaintext, as: UTF8.self) == #"{"name":"Alice","t":"join","v":1}"#)
        #expect(sealed.count == 12 + plaintext.count + 16)

        let proof = try #require(Self.hosted.hostProof(for: Self.device.publicKey))
        let mute = try #require(GuestSignal.mute(device: Self.roomKey.publicKey, on: true, at: 1_800_000_000_123).sealed(in: Self.hosted, by: Self.device, host: proof, at: Self.now))
        let muted = try #require(Data(base64Encoded: mute.content))
        let written = try #require(GuestRoomCrypto.open(muted, key: Self.hosted.contentKey, associatedData: device))
        #expect(
            String(decoding: written, as: UTF8.self)
                == #"{"at":1800000000123,"device":"\#(Self.roomKey.publicKey)","host":{"key":"\#(proof.key)","sig":"\#(proof.sig)"},"on":true,"t":"mute","v":1}"#)

        let other = Self.roomKey.publicKey
        for (signal, type) in [
            (GuestSignal.offer(to: other, link: "00000000000000f1", sdp: "v=0", name: "Bob"), "offer"),
            (.answer(to: other, link: "00000000000000f1", sdp: "v=0", name: "Bob"), "answer"),
        ] {
            let event = try #require(signal.sealed(in: Self.hosted, by: Self.device, host: nil, at: Self.now))
            let sealed = try #require(Data(base64Encoded: event.content))
            let described = try #require(GuestRoomCrypto.open(sealed, key: Self.hosted.contentKey, associatedData: device))
            #expect(
                String(decoding: described, as: UTF8.self)
                    == #"{"link":"00000000000000f1","name":"Bob","sdp":"v=0","t":"\#(type)","to":"\#(other)","v":1}"#)
        }

        // Python: hashlib.sha256(json.dumps([0, pubkey, 1800000000, 24810, [["h", id]], "a2FubnUgZ3Vlc3Q/"],
        //   separators=(",", ":")).encode()).hexdigest()
        let plain = try #require(GuestRoomEvent(content: "a2FubnUgZ3Vlc3Q/", roomID: Self.roomID, key: Self.device, at: Self.now))
        #expect(plain.id == "e460b0ad85847180591c252c7904e8cf2489c53a71d0edd93d714b72624a570e")
        #expect(plain.isSound(inRoom: Self.roomID))
        #expect(GuestRoomEvent(content: "not base64", roomID: Self.roomID, key: Self.device, at: Self.now) == nil)

        let frame = try #require(JSONSerialization.jsonObject(with: Data(plain.frame.utf8)) as? [Any])
        #expect(frame.first as? String == "EVENT")
        let sent = try #require(frame.last as? [String: Any])
        #expect(Set(sent.keys) == ["id", "pubkey", "created_at", "kind", "tags", "content", "sig"])
        #expect(sent["created_at"] as? Int == 1_800_000_000)
        #expect(sent["content"] as? String == "a2FubnUgZ3Vlc3Q/")
        #expect(plain.frame.contains(#""content":"a2FubnUgZ3Vlc3Q/""#))
    }

    @Test func aChangedEventIsDropped() throws {
        let event = try #require(GuestSignal.join(name: "Alice").sealed(in: Self.hosted, by: Self.device, host: nil, at: Self.now))
        let other = try #require(GuestSignal.leave.sealed(in: Self.hosted, by: Self.device, host: nil, at: Self.now))
        #expect(event.isSound(inRoom: Self.roomID))

        // A tampered content no longer has the event's id.
        var tampered = event
        tampered.content = other.content
        #expect(!tampered.isSound(inRoom: Self.roomID))
        // Another event's signature.
        var resigned = event
        resigned.sig = other.sig
        #expect(!resigned.isSound(inRoom: Self.roomID))
        var renamed = event
        renamed.pubkey = Self.roomKey.publicKey
        #expect(!renamed.isSound(inRoom: Self.roomID))
        var later = event
        later.createdAt += 1
        #expect(!later.isSound(inRoom: Self.roomID))
        var tagged = event
        tagged.tags.append(["p", Self.roomKey.publicKey])
        #expect(!tagged.isSound(inRoom: Self.roomID))
        var kind = event
        kind.kind = 1
        #expect(!kind.isSound(inRoom: Self.roomID))
        #expect(!event.isSound(inRoom: String(repeating: "0", count: 64)))

        // A content changed and signed anew is a sound event that does not decrypt.
        var bytes = try #require(Data(base64Encoded: event.content))
        bytes[bytes.count - 1] ^= 1
        let flipped = try #require(GuestRoomEvent(content: bytes.base64EncodedString(), roomID: Self.roomID, key: Self.device, at: Self.now))
        #expect(flipped.isSound(inRoom: Self.roomID))
        #expect(GuestSignal.open(flipped, in: Self.visited) == nil)

        // One device's content under another device's key: the key is part of what was sealed.
        let thief = GuestKey()
        let stolen = try #require(GuestRoomEvent(content: event.content, roomID: Self.roomID, key: thief, at: Self.now))
        #expect(stolen.isSound(inRoom: Self.roomID))
        #expect(GuestSignal.open(stolen, in: Self.visited) == nil)

        // The same words under another room's key.
        #expect(GuestSignal.open(event, in: Self.elsewhere) == nil)
    }

    @Test func anEventIsTakenOnceAndOnlyWhole() throws {
        let event = try #require(GuestSignal.leave.sealed(in: Self.hosted, by: Self.device, host: nil, at: Self.now))
        var filter = GuestEventFilter()
        // A second relay delivers the same event again.
        var forged = try #require(GuestSignal.end.sealed(in: Self.hosted, by: Self.device, host: nil, at: Self.now))
        forged.sig = event.sig
        let other = try #require(GuestSignal.end.sealed(in: Self.hosted, by: Self.device, host: nil, at: Self.now))
        let taken = [
            filter.takes(event, roomID: Self.roomID), filter.takes(event, roomID: Self.roomID),
            filter.takes(forged, roomID: Self.roomID), filter.takes(other, roomID: String(repeating: "0", count: 64)),
            filter.takes(other, roomID: Self.roomID),
        ]
        #expect(taken == [true, false, false, false, true])
    }

    @Test func aMalformedSignalIsNoSignal() throws {
        func opened(_ json: String) throws -> GuestSignal? {
            let device = try #require(Data(hex: Self.device.publicKey))
            let sealed = try #require(
                GuestRoomCrypto.seal(Data(json.utf8), key: Self.hosted.contentKey, associatedData: device))
            let event = try #require(GuestRoomEvent(content: sealed.base64EncodedString(), roomID: Self.roomID, key: Self.device, at: Self.now))
            return GuestSignal.open(event, in: Self.visited)?.signal
        }
        let key = Self.roomKey.publicKey
        #expect(try opened(#"{"name":"Alice","t":"join","v":1}"#) == .join(name: "Alice"))
        #expect(try opened(#"{"name":"","t":"join","v":1}"#) == .join(name: ""))
        #expect(try opened(#"{"name":"Alice","t":"join","v":2}"#) == nil)
        #expect(try opened(#"{"t":"join","v":1}"#) == nil)
        #expect(try opened(#"{"name":"Alice","t":"dance","v":1}"#) == nil)
        #expect(try opened("not json") == nil)
        // 32 code points at most, however many bytes they take.
        #expect(try opened(#"{"name":"\#(String(repeating: "\u{e4}", count: 32))","t":"join","v":1}"#) != nil)
        #expect(try opened(#"{"name":"\#(String(repeating: "\u{e4}", count: 33))","t":"join","v":1}"#) == nil)
        #expect(GuestSignal.name(String(repeating: "\u{e4}", count: 40)) == String(repeating: "\u{e4}", count: 32))
        #expect(try opened(#"{"device":"\#(key)","t":"remove","v":1}"#) == .remove(device: key))
        #expect(try opened(#"{"device":"\#(key.uppercased())","t":"remove","v":1}"#) == nil)
        #expect(try opened(#"{"device":"\#(key.dropLast(2))","t":"remove","v":1}"#) == nil)
        #expect(try opened(#"{"at":5,"device":"\#(key)","t":"mute","v":1}"#) == nil)
        #expect(try opened(#"{"device":"\#(key)","on":true,"t":"mute","v":1}"#) == nil)
        // A whole number is one however it is written.
        for (at, value) in [
            ("5", 5), ("0", 0), ("5.0", 5), ("1.8e12", 1_800_000_000_000), ("9007199254740991", 9_007_199_254_740_991),
        ] {
            let json = #"{"at":\#(at),"device":"\#(key)","on":true,"t":"mute","v":1}"#
            #expect(try opened(json) == .mute(device: key, on: true, at: value), "\(at)")
        }
        for at in [
            "-1", "1.5", "true", "false", #""5""#, "null", "[5]", "{}", "9007199254740992", "9223372036854775807",
            "9223372036854775808", "-9223372036854775809", "1e19", "1e400", "NaN",
        ] {
            #expect(try opened(#"{"at":\#(at),"device":"\#(key)","on":true,"t":"mute","v":1}"#) == nil, "\(at)")
        }
        // An app built before names in offers and answers sends none. A longer one is malformed.
        for (type, signal) in [
            ("offer", GuestSignal.offer(to: key, link: "00000000000000f1", sdp: "v=0")),
            ("answer", .answer(to: key, link: "00000000000000f1", sdp: "v=0")),
        ] {
            #expect(try opened(#"{"link":"00000000000000f1","sdp":"v=0","t":"\#(type)","to":"\#(key)","v":1}"#) == signal)
            for (length, parses) in [(32, true), (33, false)] {
                let name = String(repeating: "\u{e4}", count: length)
                let json = #"{"link":"00000000000000f1","name":"\#(name)","sdp":"v=0","t":"\#(type)","to":"\#(key)","v":1}"#
                #expect(try (opened(json) != nil) == parses, "\(type) \(length)")
            }
        }
        #expect(try opened(#"{"link":"f1","sdp":"v=0","t":"offer","to":"\#(key)","v":1}"#) == nil)
        #expect(try opened(#"{"link":"00000000000000f1","sdp":"","t":"offer","to":"\#(key)","v":1}"#) == nil)
        #expect(try opened(#"{"link":"00000000000000f1","sdp":"v=0","t":"answer","v":1}"#) == nil)
        let long = String(repeating: "a", count: 32_769)
        #expect(try opened(#"{"link":"00000000000000f1","sdp":"\#(long)","t":"offer","to":"\#(key)","v":1}"#) == nil)
    }

    @Test func theGroupsTwoEventsSurviveTheirWireFormat() throws {
        let code = Self.hosted.code
        let open = GuestRoomNotice.open(code: code, secret: Self.roomKey.secretHex)
        #expect(open.kind == 4820)
        #expect(open.content == #"{"code":"8nkyge6kca","secret":"\#(Self.roomKey.secretHex)","v":1}"#)
        #expect(GuestRoomNotice.parse(kind: 4820, content: open.content) == open)
        let closed = GuestRoomNotice.closed(code: code)
        #expect(closed.kind == 4821)
        #expect(closed.content == #"{"code":"8nkyge6kca","v":1}"#)
        #expect(GuestRoomNotice.parse(kind: 4821, content: closed.content) == closed)
        // A code is read as a person writes it.
        #expect(GuestRoomNotice.parse(kind: 4821, content: #"{"code":"8NKYG-E6KCA","v":1}"#) == closed)

        // An open is taken only when its code is the code of its secret key.
        let other = String(repeating: "0", count: 63) + "3"
        #expect(GuestRoomNotice.parse(kind: 4820, content: #"{"code":"8nkyge6kca","secret":"\#(other)","v":1}"#) == nil)
        #expect(GuestRoomNotice.parse(kind: 4820, content: closed.content) == nil)
        #expect(GuestRoomNotice.parse(kind: 4820, content: #"{"code":"8nkyge6kca","secret":"00","v":1}"#) == nil)
        #expect(GuestRoomNotice.parse(kind: 4821, content: #"{"code":"8nkyge6kca","v":2}"#) == nil)
        #expect(GuestRoomNotice.parse(kind: 4810, content: closed.content) == nil)
        #expect(GuestRoomNotice.parse(kind: 4821, content: "not json") == nil)
    }
}
