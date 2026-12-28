package app.kannu.core.client

import app.kannu.core.calls.CallLog
import app.kannu.core.models.SignOutResult
import java.io.File
import java.io.IOException
import kotlinx.serialization.SerializationException
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.boolean
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.int
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlinx.serialization.json.put

/**
 * What signing out could not do, until the person has read it. The file lies beside the storage,
 * which the sign-out deletes, and names no account. Only [begin] throws, since the account may be
 * gone when the others are called.
 */
internal class SignOutMark(rootPath: String) {
    private val file = File("$rootPath.sign-out")

    /** Null when no sign-out is unread. A file that cannot be read is a sign-out that was cut off. */
    fun read(): SignOutResult? = if (!file.exists()) null else try {
        val fields = Json.parseToJsonElement(file.readText()).jsonObject
        fun flag(name: String) = fields.getValue(name).jsonPrimitive.boolean
        fun count(name: String) = fields.getValue(name).jsonPrimitive.int
        SignOutResult(
            groupsNotLeft = count(NOT_LEFT), groupsOfOtherDevice = count(OF_OTHER_DEVICE),
            isKeyPackageLeft = flag(KEY_PACKAGE_LEFT), areDevicesNotReached = flag(DEVICES_NOT_REACHED),
            isRemoved = flag(REMOVED), areGroupsUnsure = flag(GROUPS_UNSURE),
            // A Kannu without the live map did not write it.
            isSharingUntold = fields[SHARING_UNTOLD]?.jsonPrimitive?.boolean ?: false)
    } catch (error: Exception) {
        if (error !is IOException && error !is SerializationException && error !is IllegalArgumentException &&
            error !is NoSuchElementException
        ) throw error
        CallLog.note { "the mark of a sign-out could not be read: $error" }
        SignOutResult.interrupted
    }

    /** To call before anything is deleted. Without the mark nothing would say what was cut off. */
    fun begin() = try {
        store(SignOutResult.interrupted)
    } catch (error: IOException) {
        CallLog.note { "the mark of a sign-out was not written: $error" }
        throw KannuError.StorageNotWritable
    }

    fun write(result: SignOutResult) = try {
        store(result)
    } catch (error: IOException) {
        CallLog.note { "the mark of a sign-out was not written: $error" }
    }

    private fun store(result: SignOutResult) {
        val fields = buildJsonObject {
            put(NOT_LEFT, result.groupsNotLeft)
            put(OF_OTHER_DEVICE, result.groupsOfOtherDevice)
            put(KEY_PACKAGE_LEFT, result.isKeyPackageLeft)
            put(DEVICES_NOT_REACHED, result.areDevicesNotReached)
            put(REMOVED, result.isRemoved)
            put(GROUPS_UNSURE, result.areGroupsUnsure)
            put(SHARING_UNTOLD, result.isSharingUntold)
        }
        file.writeWhole(fields.toString())
    }

    fun clear() {
        if (file.exists() && !file.delete()) CallLog.note { "the mark of a sign-out was not deleted" }
    }

    private companion object {
        const val NOT_LEFT = "groupsNotLeft"
        const val OF_OTHER_DEVICE = "groupsOfOtherDevice"
        const val KEY_PACKAGE_LEFT = "isKeyPackageLeft"
        const val DEVICES_NOT_REACHED = "areDevicesNotReached"
        const val REMOVED = "isRemoved"
        const val GROUPS_UNSURE = "areGroupsUnsure"
        const val SHARING_UNTOLD = "isSharingUntold"
    }
}
