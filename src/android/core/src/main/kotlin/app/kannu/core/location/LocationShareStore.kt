package app.kannu.core.location

import kotlinx.serialization.SerializationException
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.boolean
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.int
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlinx.serialization.json.long
import kotlinx.serialization.json.put

/**
 * A share this device runs, with what it has to know after a restart to go on with it or to end it.
 */
data class OwnLocationShare(
    val groupId: String,
    val share: String,
    /** The share's end in seconds since 1970. Null for one that runs until the person stops it. */
    val until: Long? = null,
    /** Null once it has ended, and for one that another device runs. */
    val current: Keys? = null,
    /** Earlier keys whose closing event has still to go. */
    val replaced: List<Keys> = emptyList(),
    /** The `at` of the last 4840. */
    val at: Long = 0,
    /** Whether a 4840 with the current keys was published at the last look. */
    val isAnnounced: Boolean = false,
    /** The group's epoch when the current keys were made. */
    val epoch: ULong = 0u,
    /** Its members then, with the number of devices of each. */
    val devices: Map<String, Int> = emptyMap(),
    /**
     * Set before anything is sent. The share stays here until its 4841, while that is owed, was
     * published and its closing events have gone out.
     */
    val hasEnded: Boolean = false,
    val owesOff: Boolean = false,
) {
    /** The secret half of the 4840's author, and its key. */
    data class Keys(
        val secret: String,
        val key: String,
        /** The `created_at` of the last position under them, sent or only tried, 0 before the first. */
        val lastEventAt: Long = 0,
        /** When a relay last took one, in seconds since 1970, 0 before the first. */
        val lastSentAt: Long = 0,
    ) {
        /** Null for a secret that is no key. */
        val author: PositionKey? get() = PositionKey.fromSecretHex(secret)

        // Without the secret and the key, so that no log holds them.
        override fun toString(): String = "Keys"

        companion object {
            fun random() = Keys(PositionKey.random().secretHex, LocationCrypto.randomBytes(32).toHex())
        }
    }

    /** Whether positions still go out for it. */
    fun isRunning(nowSeconds: Long): Boolean = !hasEnded && current != null && (until == null || nowSeconds < until)

    override fun toString(): String = "OwnLocationShare(${share.take(8)})"

    companion object {
        private const val VERSION = 1

        /** What a store keeps for an account's shares. */
        fun json(shares: List<OwnLocationShare>): String = buildJsonObject {
            put("version", VERSION)
            put("shares", JsonArray(shares.map(::written)))
        }.toString()

        /** Throws a [SerializationException] or an [IllegalArgumentException] for a text [json] did not write. */
        fun fromJson(text: String): List<OwnLocationShare> {
            val fields = Json.parseToJsonElement(text).jsonObject
            require(fields.field("version").jsonPrimitive.int == VERSION) { "another version's location shares" }
            return fields.field("shares").jsonArray.map { read(it.jsonObject) }
        }

        private fun JsonObject.field(name: String): JsonElement =
            requireNotNull(get(name)) { "kept location shares without $name" }

        private fun written(share: OwnLocationShare) = buildJsonObject {
            put("group", share.groupId)
            put("share", share.share)
            share.until?.let { put("until", it) }
            share.current?.let { put("current", written(it)) }
            put("replaced", JsonArray(share.replaced.map(::written)))
            put("at", share.at)
            put("isAnnounced", share.isAnnounced)
            put("epoch", share.epoch.toLong())
            put("devices", buildJsonObject { for ((id, count) in share.devices) put(id, count) })
            put("hasEnded", share.hasEnded)
            put("owesOff", share.owesOff)
        }

        private fun written(keys: Keys) = buildJsonObject {
            put("secret", keys.secret)
            put("key", keys.key)
            put("lastEventAt", keys.lastEventAt)
            put("lastSentAt", keys.lastSentAt)
        }

        private fun read(fields: JsonObject) = OwnLocationShare(
            groupId = fields.field("group").jsonPrimitive.content,
            share = fields.field("share").jsonPrimitive.content,
            until = fields["until"]?.jsonPrimitive?.long,
            current = fields["current"]?.let { keys(it.jsonObject) },
            replaced = fields.field("replaced").jsonArray.map { keys(it.jsonObject) },
            at = fields.field("at").jsonPrimitive.long,
            isAnnounced = fields.field("isAnnounced").jsonPrimitive.boolean,
            epoch = fields.field("epoch").jsonPrimitive.long.toULong(),
            devices = fields.field("devices").jsonObject.mapValues { it.value.jsonPrimitive.int },
            hasEnded = fields.field("hasEnded").jsonPrimitive.boolean,
            owesOff = fields.field("owesOff").jsonPrimitive.boolean,
        )

        private fun keys(fields: JsonObject) = Keys(
            secret = fields.field("secret").jsonPrimitive.content, key = fields.field("key").jsonPrimitive.content,
            lastEventAt = fields.field("lastEventAt").jsonPrimitive.long,
            lastSentAt = fields.field("lastSentAt").jsonPrimitive.long,
        )
    }
}

/**
 * Where a device keeps the shares it runs, by account. They hold secret keys: a real store is one that
 * only this device can read, and nothing of them is logged. Both calls block, and both throw when the
 * store cannot be read or written.
 */
interface LocationShareStore {
    fun load(accountId: String): List<OwnLocationShare>

    /** Replaces what was kept. An empty list leaves nothing of the account. */
    fun save(accountId: String, shares: List<OwnLocationShare>)
}
