import CommonCrypto
import CryptoKit
import Foundation
import P256K

/// A secp256k1 key pair: a guest room's own key, and the key a device makes for one stay in a
/// room. The only file that imports the secp256k1 library.
public struct GuestKey: Sendable, Equatable {
    let secret: Data
    /// The public key as BIP-340 writes it: 32 bytes, here in lowercase hex.
    public let publicKey: String

    public init() {
        while true {
            // A random 32 bytes are no key with a chance below 2^-128.
            guard let made = try? P256K.Schnorr.PrivateKey() else { continue }
            secret = made.dataRepresentation
            publicKey = made.xonly.dataRepresentation.hex
            return
        }
    }

    public init?(secretHex: String) {
        guard let secret = Data(hex: secretHex), secret.count == 32,
            let key = try? P256K.Schnorr.PrivateKey(dataRepresentation: secret)
        else { return nil }
        self.secret = secret
        publicKey = key.xonly.dataRepresentation.hex
    }

    var secretHex: String { secret.hex }

    /// The BIP-340 signature over a message of 32 bytes, which is signed as it is.
    /// `auxiliaryRand` is BIP-340's 32 bytes of extra randomness; nil takes fresh ones.
    func signature(over message: Data, auxiliaryRand: Data? = nil) -> Data? {
        guard message.count == 32, let key = try? P256K.Schnorr.PrivateKey(dataRepresentation: secret)
        else { return nil }
        let signature =
            if let auxiliaryRand {
                try? key.signature(message: message, auxiliaryRand: auxiliaryRand)
            } else {
                try? key.signature(message: message)
            }
        return signature?.dataRepresentation
    }

    static func isValid(signature: Data, over message: Data, publicKey: Data) -> Bool {
        guard message.count == 32, let key = try? P256K.Schnorr.XonlyKey(dataRepresentation: publicKey),
            let signature = try? P256K.Schnorr.SchnorrSignature(dataRepresentation: signature)
        else { return false }
        return key.isValid(signature, for: message)
    }
}

enum GuestRoomCrypto {
    static func pbkdf2(password: Data, salt: String, rounds: UInt32, count: Int) -> Data {
        var derived = [UInt8](repeating: 0, count: count)
        let salt = Array(salt.utf8)
        let status = password.withUnsafeBytes { bytes in
            CCKeyDerivationPBKDF(
                CCPBKDFAlgorithm(kCCPBKDF2), bytes.baseAddress?.assumingMemoryBound(to: CChar.self), bytes.count,
                salt, salt.count, CCPseudoRandomAlgorithm(kCCPRFHmacAlgSHA256), rounds, &derived, count)
        }
        precondition(status == kCCSuccess)
        return Data(derived)
    }

    static func sha256(_ data: Data) -> Data {
        Data(SHA256.hash(data: data))
    }

    /// 12 random bytes, or those of `nonce`, then the ciphertext, then the tag.
    static func seal(_ plaintext: Data, key: Data, associatedData: Data, nonce: Data? = nil) -> Data? {
        guard let nonce = try? nonce.map({ try AES.GCM.Nonce(data: $0) }) ?? AES.GCM.Nonce() else { return nil }
        return try? AES.GCM.seal(plaintext, using: SymmetricKey(data: key), nonce: nonce, authenticating: associatedData)
            .combined
    }

    static func open(_ sealed: Data, key: Data, associatedData: Data) -> Data? {
        guard let box = try? AES.GCM.SealedBox(combined: sealed) else { return nil }
        return try? AES.GCM.open(box, using: SymmetricKey(data: key), authenticating: associatedData)
    }
}

extension Data {
    /// Nil unless the text is an even number of lowercase hex digits.
    init?(hex: String) {
        let digits = Array(hex.utf8)
        guard digits.count % 2 == 0 else { return nil }
        var bytes = [UInt8]()
        bytes.reserveCapacity(digits.count / 2)
        for index in stride(from: 0, to: digits.count, by: 2) {
            guard let high = Self.value(of: digits[index]), let low = Self.value(of: digits[index + 1])
            else { return nil }
            bytes.append(high << 4 | low)
        }
        self.init(bytes)
    }

    /// Nil unless the text is base64 with the padding it needs. Foundation alone also reads one
    /// with padding to spare or in the middle, which the other platforms drop.
    init?(paddedBase64 text: String) {
        let padding = text.utf8.drop { $0 != UInt8(ascii: "=") }
        guard text.utf8.count % 4 == 0, padding.count <= 2, padding.allSatisfy({ $0 == UInt8(ascii: "=") })
        else { return nil }
        self.init(base64Encoded: text)
    }

    var hex: String {
        let digits = Array("0123456789abcdef".utf8)
        return String(decoding: flatMap { [digits[Int($0 >> 4)], digits[Int($0 & 15)]] }, as: UTF8.self)
    }

    private static func value(of digit: UInt8) -> UInt8? {
        switch digit {
        case 48...57: digit - 48
        case 97...102: digit - 87
        default: nil
        }
    }
}
