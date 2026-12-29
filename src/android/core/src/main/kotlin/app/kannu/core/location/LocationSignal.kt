package app.kannu.core.location

import java.math.BigDecimal
import java.math.RoundingMode
import kotlinx.serialization.ExperimentalSerializationApi
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.JsonUnquotedLiteral
import kotlinx.serialization.json.add
import kotlinx.serialization.json.addJsonArray
import kotlinx.serialization.json.buildJsonArray
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put
import kotlinx.serialization.json.putJsonArray

private const val VERSION = 1

private val Map<String, Any?>.isOfThisVersion: Boolean
    get() = whole("v", VERSION.toLong()..VERSION.toLong()) != null

/**
 * The two events that tell a group of a member's location share, sent and read like the voice
 * room's. src/docs/map.md has the spec every platform implements.
 */
sealed interface LocationShareNotice {
    /** The share's id, which every change of key keeps: 16 bytes in lowercase hex. */
    val share: String

    /**
     * [at] is when it was sent, in milliseconds since 1970, [author] the public key that signs the
     * positions, and [key] the one that encrypts them. [until] is the share's end in seconds since
     * 1970, and null for one that runs until the person stops it.
     */
    data class On(
        override val share: String, val at: Long, val author: String, val key: String, val until: Long? = null,
    ) : LocationShareNotice {
        // Never the key, which a log would keep.
        override fun toString(): String = "On(${share.take(8)})"
    }

    data class Off(override val share: String) : LocationShareNotice

    val kind: Int
        get() = when (this) {
            is On -> ON_KIND
            is Off -> OFF_KIND
        }

    /** The event's JSON, its keys in alphabetical order. */
    fun content(): String = buildJsonObject {
        val on = this@LocationShareNotice as? On
        if (on != null) {
            put("at", on.at)
            put("author", on.author)
            put("key", on.key)
        }
        put("share", share)
        on?.until?.let { put("until", it) }
        put("v", VERSION)
    }.toString()

    companion object {
        const val ON_KIND = 4840
        const val OFF_KIND = 4841

        /** 2^53 - 1, the largest whole number that every platform's JSON reads exactly. */
        const val MAX_AT = 9_007_199_254_740_991

        /**
         * A 4840 has some 300 bytes. A longer content is not read, since every look reads each notice
         * that the group has stored.
         */
        private const val MAX_CONTENT_BYTES = 1024
        private const val SHARE_BYTES = 16

        fun randomShare(): String = LocationCrypto.randomBytes(SHARE_BYTES).toHex()

        /** Null for another kind, another version and a malformed or too long content. */
        fun parse(kind: Int, content: String): LocationShareNotice? {
            if (kind != ON_KIND && kind != OFF_KIND || content.toByteArray().size > MAX_CONTENT_BYTES) return null
            val wire = StrictJson.objectOf(content)?.takeIf { it.isOfThisVersion } ?: return null
            val share = wire.hex("share", SHARE_BYTES) ?: return null
            if (kind == OFF_KIND) return Off(share)
            val until = wire.whole("until", 0..MAX_AT)
            if (until == null && "until" in wire) return null
            return On(
                share, at = wire.whole("at", 0..MAX_AT) ?: return null, author = wire.hex("author", 32) ?: return null,
                key = wire.hex("key", 32) ?: return null, until)
        }
    }
}

/**
 * Where a phone was, in WGS 84 degrees. [accuracy] is in whole metres, and a phone that does not
 * know it gives a negative one, which is never sent. [measuredAt] is in seconds since 1970.
 */
data class Position(val latitude: Double, val longitude: Double, val accuracy: Long, val measuredAt: Long) {
    // False for a NaN, which is in no range.
    val isSound: Boolean
        get() = latitude in -90.0..90.0 && longitude in -180.0..180.0 && accuracy in 0..MAX_ACCURACY

    // Never where, which a log would keep.
    override fun toString(): String = "Position"

    companion object {
        const val MAX_ACCURACY = 100_000L
    }
}

/** What a position's event holds: a position, or null in the closing event that takes the last one away. */
data class OpenedPosition(val position: Position?)

/**
 * A position as it travels through a relay: a Nostr event of kind 34830, which a relay replaces with
 * the next one of the same key, with the encrypted position as its content. [pubkey] is the share's
 * author.
 */
data class PositionEvent(
    val id: String, val pubkey: String, val createdAt: Long, val kind: Long, val tags: List<List<String>>,
    val content: String, val sig: String,
) {
    /** When a relay deletes it, in seconds since 1970, or null when the tags are not a position's. */
    val expiration: Long?
        get() {
            // 15 digits stay below 2^53 and need no check for overflow.
            val text = tags.getOrNull(1)?.getOrNull(1)?.takeIf { it.length in 1..15 && it.all { c -> c in '0'..'9' } }
            // Also refuses zeros in front, which another device would hash as they stand.
            return text?.toLong()?.takeIf { tags == tagsOf(it) }
        }

    /**
     * Whether this is a position's event, whole and signed by the key it names: its kind, its two
     * tags, its length, its id and its signature.
     */
    val isSound: Boolean
        get() {
            if (kind != KIND || expiration.let { it == null || it - LIFETIME != createdAt }) return false
            if (content.length != CONTENT_LENGTH || content.base64Bytes() == null) return false
            if (!pubkey.isHex(32) || !sig.isHex(64)) return false
            val hash = hash(pubkey, createdAt, tags, content)
            return hash.toHex() == id && LocationCrypto.isSignedBy(pubkey.hexBytes(), hash, sig.hexBytes())
        }

    /** Null for an event that does not decrypt under the share's key and for a malformed text. */
    fun open(key: String): OpenedPosition? {
        if (!key.isHex(32) || !pubkey.isHex(32)) return null
        val sealed = content.base64Bytes() ?: return null
        val text = LocationCrypto.open(sealed, key.hexBytes(), pubkey.hexBytes())
        if (text?.size != TEXT_BYTES) return null
        val wire = StrictJson.objectOf(text)?.takeIf { it.isOfThisVersion } ?: return null
        if ("end" in wire) return if (wire["end"] == true) OpenedPosition(null) else null
        val position = Position(
            latitude = wire["lat"] as? Double ?: return null, longitude = wire["lon"] as? Double ?: return null,
            accuracy = wire.whole("acc", 0..Position.MAX_ACCURACY) ?: return null,
            measuredAt = wire.whole("ts", createdAt - MAX_MEASURED_BEFORE..createdAt) ?: return null)
        return if (position.isSound) OpenedPosition(position) else null
    }

    fun json(): JsonObject = buildJsonObject {
        put("content", content)
        put("created_at", createdAt)
        put("id", id)
        put("kind", kind)
        put("pubkey", pubkey)
        put("sig", sig)
        putJsonArray("tags") { for (tag in tags) addJsonArray { tag.forEach(::add) } }
    }

    /** The message that hands the event to a relay. */
    fun frame(): String = buildJsonArray {
        add("EVENT")
        add(json())
    }.toString()

    // Nothing of the event, whose author a log would keep.
    override fun toString(): String = "PositionEvent"

    companion object {
        const val KIND = 34830L

        /** How long a relay keeps one, in seconds. */
        const val LIFETIME = 24 * 3600L

        /** How long before its event a position may have been measured, in seconds. */
        const val MAX_MEASURED_BEFORE = 3600L

        /** Every text is filled up to this, so that its size does not tell a position from an end. */
        const val TEXT_BYTES = 256
        const val CONTENT_LENGTH = 380
        private const val DECIMALS = 6

        /**
         * Encrypts and signs a position, or without one the closing event, at [createdAt] in seconds
         * since 1970. Null for a position that is not sound and for one measured too long before.
         */
        fun make(position: Position?, author: PositionKey, key: String, createdAt: Long): PositionEvent? {
            if (!key.isHex(32)) return null
            // The satellites' clock can run ahead of the phone's own.
            val measuredAt = position?.measuredAt?.coerceAtMost(createdAt)
            if (position?.isSound == false || measuredAt != null && createdAt - measuredAt > MAX_MEASURED_BEFORE)
                return null
            val text = buildJsonObject {
                if (position == null) put("end", true)
                else {
                    put("acc", position.accuracy)
                    put("lat", degrees(position.latitude))
                    put("lon", degrees(position.longitude))
                    put("ts", measuredAt)
                }
                put("v", VERSION)
            }.toString().padEnd(TEXT_BYTES)
            val device = author.publicKey
            val content = LocationCrypto.seal(text.toByteArray(), key.hexBytes(), device.hexBytes()).base64()
            // Never the share's end, which would write the phone's midnight for anyone to read.
            val tags = tagsOf(createdAt + LIFETIME)
            val hash = hash(device, createdAt, tags, content)
            return PositionEvent(
                hash.toHex(), device, createdAt, KIND, tags, content, author.signature(hash).toHex())
        }

        /** Degrees with a point in every language, without an exponent and without zeros at the end. */
        @OptIn(ExperimentalSerializationApi::class)
        private fun degrees(value: Double): JsonPrimitive {
            val rounded = BigDecimal(value).setScale(DECIMALS, RoundingMode.HALF_EVEN)
            return JsonUnquotedLiteral(
                if (rounded.signum() == 0) "0" else rounded.stripTrailingZeros().toPlainString())
        }

        private fun tagsOf(expiration: Long) = listOf(listOf("d", "position"), listOf("expiration", "$expiration"))

        /** Of what NIP-01 hashes for the event's id. */
        private fun hash(pubkey: String, createdAt: Long, tags: List<List<String>>, content: String): ByteArray =
            LocationCrypto.sha256(buildJsonArray {
                add(0)
                add(pubkey)
                add(createdAt)
                add(KIND)
                addJsonArray { for (tag in tags) addJsonArray { tag.forEach(::add) } }
                add(content)
            }.toString())

        /** An event as a relay sends it, or null for JSON that is no event. */
        fun of(json: JsonObject): PositionEvent? {
            fun text(value: Any?) = (value as? JsonPrimitive)?.takeIf { it.isString }?.content
            fun number(value: Any?) = (value as? JsonPrimitive)?.takeIf { !it.isString }?.content?.toLongOrNull()
            return PositionEvent(
                id = text(json["id"]) ?: return null, pubkey = text(json["pubkey"]) ?: return null,
                createdAt = number(json["created_at"]) ?: return null, kind = number(json["kind"]) ?: return null,
                tags = (json["tags"] as? JsonArray ?: return null).map { tag ->
                    (tag as? JsonArray ?: return null).map { text(it) ?: return null }
                },
                content = text(json["content"]) ?: return null, sig = text(json["sig"]) ?: return null)
        }

        /** What asks a relay for the newest position of each author, under the name [id]. */
        fun request(id: String, authors: List<String>): String = buildJsonArray {
            add("REQ")
            add(id)
            add(buildJsonObject {
                putJsonArray("#d") { add("position") }
                putJsonArray("authors") { authors.forEach(::add) }
                putJsonArray("kinds") { add(KIND) }
            })
        }.toString()
    }
}
