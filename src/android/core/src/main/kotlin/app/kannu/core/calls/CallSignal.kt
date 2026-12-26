package app.kannu.core.calls

import java.security.SecureRandom
import kotlinx.serialization.SerializationException
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.booleanOrNull
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.intOrNull
import kotlinx.serialization.json.longOrNull
import kotlinx.serialization.json.put
import kotlinx.serialization.json.putJsonObject

/**
 * One device in a group's voice room. MarmotKit authenticates the account of an event's sender and
 * nothing about its device, so the session is the device's own claim: a random value it picks at
 * every join. Only a device of that account can use it.
 */
data class CallPeer(val accountId: String, val sessionId: String) : Comparable<CallPeer> {
    /** Account first, so every platform ranks two peers the same way. */
    override fun compareTo(other: CallPeer): Int =
        compareValuesBy(this, other, CallPeer::accountId, CallPeer::sessionId)
}

/**
 * The voice room's events as they travel in the group. src/docs/design.md has the spec the other
 * platforms implement.
 */
sealed interface CallSignal {
    data object Join : CallSignal
    data object Leave : CallSignal
    data class Offer(val to: CallPeer, val link: String, val sdp: String) : CallSignal
    data class Answer(val to: CallPeer, val link: String, val sdp: String) : CallSignal

    /**
     * The device is in the room, and whether its person hears nobody. The highest [number] of a stay
     * is the newest, whatever order they arrive in.
     */
    data class Here(val isDeafened: Boolean, val number: Long) : CallSignal

    val kind: Int
        get() = when (this) {
            Join -> JOIN_KIND
            Leave -> LEAVE_KIND
            is Offer -> OFFER_KIND
            is Answer -> ANSWER_KIND
            is Here -> HERE_KIND
        }

    /** The event's JSON, its keys in alphabetical order. */
    fun content(session: String): String = when (this) {
        Join, Leave -> wire(session)
        is Offer -> wire(session, to, link, sdp)
        is Answer -> wire(session, to, link, sdp)
        is Here -> wire(session, here = this)
    }

    companion object {
        const val JOIN_KIND = 4810
        const val LEAVE_KIND = 4811
        const val OFFER_KIND = 4812
        const val ANSWER_KIND = 4813
        const val HERE_KIND = 4814

        /** The highest whole number that every platform's JSON reads exactly. */
        const val MAX_NUMBER = 9_007_199_254_740_991

        const val MAX_DESCRIPTION_BYTES = 32_768
        private const val VERSION = 1
        private val random = SecureRandom()

        /** A new session or link identifier: 8 random bytes in lowercase hex. */
        fun randomId(): String = java.lang.Long.toHexString(random.nextLong()).padStart(16, '0')

        fun isId(text: String): Boolean = text.length == 16 && text.all { it in '0'..'9' || it in 'a'..'f' }

        private fun wire(
            session: String, to: CallPeer? = null, link: String? = null, sdp: String? = null, here: Here? = null,
        ) =
            buildJsonObject {
                if (here != null) put("deafened", here.isDeafened)
                if (link != null) put("link", link)
                if (here != null) put("n", here.number)
                if (sdp != null) put("sdp", sdp)
                put("session", session)
                if (to != null) putJsonObject("to") {
                    put("account", to.accountId)
                    put("session", to.sessionId)
                }
                put("v", VERSION)
            }.toString()

        /** The sending session and its signal, or null for another kind or version or a malformed event. */
        fun parse(kind: Int, content: String): Pair<String, CallSignal>? {
            if (kind !in JOIN_KIND..HERE_KIND) return null
            val wire = try {
                Json.parseToJsonElement(content) as? JsonObject
            } catch (_: SerializationException) {
                null
            } ?: return null
            val session = wire.id("session")
            if (wire.version != VERSION || session == null) return null
            when (kind) {
                JOIN_KIND -> return session to Join
                LEAVE_KIND -> return session to Leave
                HERE_KIND -> {
                    val isDeafened = wire.bare("deafened")?.booleanOrNull ?: return null
                    val number = wire.bare("n")?.longOrNull?.takeIf { it in 1..MAX_NUMBER } ?: return null
                    return session to Here(isDeafened, number)
                }
            }
            val target = wire["to"] as? JsonObject ?: return null
            val to = CallPeer(
                target.text("account")?.takeIf(String::isNotEmpty) ?: return null, target.id("session") ?: return null)
            val link = wire.id("link") ?: return null
            val sdp = wire.text("sdp") ?: return null
            if (sdp.isEmpty() || sdp.encodeToByteArray().size > MAX_DESCRIPTION_BYTES) return null
            return session to if (kind == OFFER_KIND) Offer(to, link, sdp) else Answer(to, link, sdp)
        }

        private val JsonObject.version: Int?
            get() = bare("v")?.intOrNull

        /** A value that is no text. */
        private fun JsonObject.bare(key: String): JsonPrimitive? = (this[key] as? JsonPrimitive)?.takeIf { !it.isString }

        private fun JsonObject.text(key: String): String? =
            (this[key] as? JsonPrimitive)?.takeIf { it.isString }?.content

        private fun JsonObject.id(key: String): String? = text(key)?.takeIf(::isId)
    }
}
