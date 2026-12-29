package app.kannu.core.location

import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import app.kannu.core.calls.CallLog
import app.kannu.core.client.writeWhole
import java.io.File
import java.io.IOException
import java.security.KeyStore
import javax.crypto.AEADBadTagException
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

/**
 * Keeps each account's shares in a file of its own under [directory], encrypted with a key that never
 * leaves the phone. [find] gives that key, or null where there is none, and [make] makes one.
 */
class EncryptedShareStore(
    private val directory: File, private val find: () -> SecretKey?, private val make: () -> SecretKey,
) : LocationShareStore {
    private fun file(accountId: String) = File(directory, accountId)

    override fun load(accountId: String): List<OwnLocationShare> {
        val file = file(accountId)
        if (!file.exists()) return emptyList()
        val sealed = file.readBytes()
        val text = find()?.let { open(sealed, it) }
        if (text == null) {
            // Nobody can read it any more, so waiting for the key would end every later start too.
            CallLog.note { "the kept location shares were sealed with a key that is gone" }
            file.delete()
            return emptyList()
        }
        return OwnLocationShare.fromJson(text)
    }

    override fun save(accountId: String, shares: List<OwnLocationShare>) {
        val file = file(accountId)
        if (shares.isEmpty()) {
            if (file.exists() && !file.delete()) throw IOException("the location shares were not deleted")
            return
        }
        directory.mkdirs()
        val cipher = Cipher.getInstance(TRANSFORMATION).apply { init(Cipher.ENCRYPT_MODE, find() ?: make()) }
        file.writeWhole(cipher.iv + cipher.doFinal(OwnLocationShare.json(shares).toByteArray()))
    }

    /** The shares of any account that have not ended, for a moment when none is open. */
    fun runningShares(nowSeconds: Long): List<OwnLocationShare> = directory.list().orEmpty()
        .filter(ACCOUNT_ID::matches).flatMap(::load).filter { it.isRunning(nowSeconds) }

    private fun open(sealed: ByteArray, key: SecretKey): String? = try {
        val cipher = Cipher.getInstance(TRANSFORMATION)
        cipher.init(Cipher.DECRYPT_MODE, key, GCMParameterSpec(TAG_BITS, sealed, 0, NONCE_LENGTH))
        cipher.doFinal(sealed, NONCE_LENGTH, sealed.size - NONCE_LENGTH).decodeToString()
    } catch (_: AEADBadTagException) {
        null
    }

    companion object {
        private const val TRANSFORMATION = "AES/GCM/NoPadding"
        private const val TAG_BITS = 128
        private const val NONCE_LENGTH = 12
        private const val KEY_STORE = "AndroidKeyStore"
        private val ACCOUNT_ID = Regex("[0-9a-f]{64}")

        /** With a key of the system's key store, under [alias]. */
        fun inKeyStore(directory: File, alias: String) = EncryptedShareStore(
            directory,
            find = { KeyStore.getInstance(KEY_STORE).apply { load(null) }.getKey(alias, null) as SecretKey? },
            make = {
                val purposes = KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT
                val parameters = KeyGenParameterSpec.Builder(alias, purposes)
                    .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                    .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).setKeySize(256).build()
                KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, KEY_STORE)
                    .apply { init(parameters) }.generateKey()
            })
    }
}
