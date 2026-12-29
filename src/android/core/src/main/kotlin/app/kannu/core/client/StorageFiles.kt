package app.kannu.core.client

import app.kannu.core.calls.CallLog
import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.nio.file.Files
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put

/**
 * MarmotKit's storage as files, for what its calls do not say. Its list of accounts leaves out one
 * whose record it cannot read, without an error.
 */
internal class StorageFiles(rootPath: String) {
    private val root = File(rootPath)

    val isEmpty: Boolean get() = entries(root).isEmpty()

    /** Whether a key is still to delete, which the next start tries again. */
    val hasKeyToDelete: Boolean
        // MarmotKit writes an entry under a name with a dot in front, then renames it.
        get() = entriesIfThere(File(root, ".pending-credential-cleanups"))
            .any { it.endsWith(".json") && !it.startsWith(".") } ||
            accountDirectories().any { isHalfMade(it, entries(it)) }

    /** Whether anything of an account is there that is not among those MarmotKit lists by [labels]. */
    fun holdsAccountBeside(labels: List<String>): Boolean = accountDirectories().any {
        it.name !in labels && entries(it).let { names -> names.isNotEmpty() && !isHalfMade(it, names) }
    }

    /**
     * An app ended while MarmotKit made or took in a key leaves the key with no account that names
     * it. With the record MarmotKit had yet to write, the account can be removed, and its key with
     * it. MarmotKit's own start would take a key it made into use again.
     */
    fun recordHalfMadeAccounts() {
        for (directory in accountDirectories()) {
            if (!isHalfMade(directory, directory.list()?.asList() ?: continue)) continue
            val record = buildJsonObject {
                put("label", directory.name)
                put("account_id_hex", directory.name)
                put("local_signing", true)
                put("signed_out", true)
            }
            try {
                File(directory, ACCOUNT_RECORD).writeWhole(record.toString())
            } catch (error: IOException) {
                CallLog.note { "a half-made account could not be recorded: $error" }
            }
        }
    }

    /** Returns whether nothing is left. */
    fun erase(): Boolean {
        root.listFiles().orEmpty().forEach(File::deleteRecursively)
        return root.list().isNullOrEmpty()
    }

    private fun accountDirectories(): List<File> {
        val accounts = File(root, "accounts")
        return entriesIfThere(accounts).map { File(accounts, it) }.filterNot(File::isFile)
    }

    private fun isHalfMade(directory: File, names: List<String>) =
        ACCOUNT_ID.matches(directory.name) && names - "$ACCOUNT_RECORD$UNFINISHED" == listOf(SETUP_RECORD)

    private fun entriesIfThere(directory: File): List<String> =
        if (Files.notExists(directory.toPath())) emptyList() else entries(directory)

    private fun entries(directory: File): List<String> =
        directory.list()?.asList() ?: throw KannuError.AccountUnreadable

    private companion object {
        const val ACCOUNT_RECORD = "account.json"
        const val SETUP_RECORD = ".account-setup.json"
        val ACCOUNT_ID = Regex("[0-9a-f]{64}")
    }
}

private const val UNFINISHED = ".new"

/** Writes the text so that the file is there whole or as it was, also when the app is ended meanwhile. */
internal fun File.writeWhole(text: String) = writeWhole(text.toByteArray())

internal fun File.writeWhole(bytes: ByteArray) {
    val whole = File(path + UNFINISHED)
    FileOutputStream(whole).use {
        it.write(bytes)
        it.fd.sync()
    }
    if (!whole.renameTo(this)) throw IOException("$name could not be put in place")
}
