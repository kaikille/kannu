package app.kannu.core.location

import fr.acinq.secp256k1.Secp256k1
import fr.acinq.secp256k1.Secp256k1Exception
import java.security.GeneralSecurityException
import java.security.MessageDigest
import java.security.SecureRandom
import java.util.Base64
import javax.crypto.Cipher
import javax.crypto.spec.GCMParameterSpec
import javax.crypto.spec.SecretKeySpec

/** What a position's event is encrypted, hashed and signed with. */
internal object LocationCrypto {
    private const val NONCE_BYTES = 12
    private const val TAG_BITS = 128
    private val random = SecureRandom()

    fun randomBytes(count: Int): ByteArray = ByteArray(count).also(random::nextBytes)

    /** The nonce, the ciphertext and the tag, encrypted with AES-256-GCM. */
    fun seal(plaintext: ByteArray, key: ByteArray, associated: ByteArray, nonce: ByteArray): ByteArray =
        nonce + cipher(Cipher.ENCRYPT_MODE, key, associated, nonce).doFinal(plaintext)

    fun seal(plaintext: ByteArray, key: ByteArray, associated: ByteArray): ByteArray =
        seal(plaintext, key, associated, randomBytes(NONCE_BYTES))

    /** Null for bytes that were not sealed with this key for [associated]. */
    fun open(sealed: ByteArray, key: ByteArray, associated: ByteArray): ByteArray? = try {
        if (sealed.size < NONCE_BYTES) null
        else cipher(Cipher.DECRYPT_MODE, key, associated, sealed.copyOf(NONCE_BYTES))
            .doFinal(sealed, NONCE_BYTES, sealed.size - NONCE_BYTES)
    } catch (_: GeneralSecurityException) {
        null
    }

    private fun cipher(mode: Int, key: ByteArray, associated: ByteArray, nonce: ByteArray): Cipher =
        Cipher.getInstance("AES/GCM/NoPadding").apply {
            init(mode, SecretKeySpec(key, "AES"), GCMParameterSpec(TAG_BITS, nonce))
            updateAAD(associated)
        }

    fun sha256(text: String): ByteArray = MessageDigest.getInstance("SHA-256").digest(text.toByteArray())

    fun isSignedBy(publicKey: ByteArray, hash: ByteArray, signature: ByteArray): Boolean = try {
        Secp256k1.verifySchnorr(signature, hash, publicKey)
    } catch (_: Secp256k1Exception) {
        // A public key that is no point of the curve.
        false
    }
}

/** A share's own key pair, which signs its positions. Its secret never leaves the phone. */
class PositionKey private constructor(private val secret: ByteArray) {
    /** 32 bytes in lowercase hex. */
    val publicKey: String =
        Secp256k1.pubKeyCompress(Secp256k1.pubkeyCreate(secret)).drop(1).toByteArray().toHex()

    /** For the store of shares alone. */
    val secretHex: String get() = secret.toHex()

    internal fun signature(hash: ByteArray, extra: ByteArray = LocationCrypto.randomBytes(32)): ByteArray =
        Secp256k1.signSchnorr(hash, secret, extra)

    // Never the secret, which a log would keep.
    override fun toString(): String = "PositionKey(${publicKey.take(8)})"

    companion object {
        fun random(): PositionKey {
            while (true) of(LocationCrypto.randomBytes(32))?.let { return it }
        }

        fun fromSecretHex(secret: String): PositionKey? = if (secret.isHex(32)) of(secret.hexBytes()) else null

        private fun of(secret: ByteArray): PositionKey? =
            if (Secp256k1.secKeyVerify(secret)) PositionKey(secret) else null
    }
}

internal fun ByteArray.toHex(): String = joinToString("") { "%02x".format(null, it) }

/** The bytes of a text that [isHex] took. */
internal fun String.hexBytes(): ByteArray = ByteArray(length / 2) { substring(it * 2, it * 2 + 2).toInt(16).toByte() }

/** Null for text that is not Base64 as this app writes it: padded, and with no bit left over. */
internal fun String.base64Bytes(): ByteArray? = try {
    Base64.getDecoder().decode(this).takeIf { it.base64() == this }
} catch (_: IllegalArgumentException) {
    null
}

internal fun ByteArray.base64(): String = Base64.getEncoder().encodeToString(this)
