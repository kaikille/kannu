package app.kannu.core.location

import java.nio.ByteBuffer
import java.nio.charset.CharacterCodingException

/**
 * Reads JSON as the live map's spec wants it read, so that every platform takes and refuses the
 * same events. kotlinx.serialization takes an object with a key twice and keeps the last one.
 */
internal class StrictJson private constructor(private val text: String) {
    private var at = 0

    private class Malformed : Exception(null, null, false, false)

    private fun document(): Any? {
        val value = read(0)
        skipSpace()
        if (at != text.length) throw Malformed()
        return value
    }

    private fun next(): Char = text.getOrNull(at) ?: throw Malformed()

    private fun take(expected: Char) {
        if (next() != expected) throw Malformed()
        at += 1
    }

    private fun skipSpace() {
        while (at < text.length && text[at] in " \t\n\r") at += 1
    }

    private fun read(depth: Int): Any? {
        if (depth > MAX_DEPTH) throw Malformed()
        skipSpace()
        when (next()) {
            '{' -> return readObject(depth)
            '[' -> return readArray(depth)
            '"' -> return readString()
        }
        for ((word, value) in words) {
            if (!text.startsWith(word, at)) continue
            at += word.length
            return value
        }
        return readNumber()
    }

    private fun readObject(depth: Int): Map<String, Any?> {
        at += 1
        val members = mutableMapOf<String, Any?>()
        skipSpace()
        if (next() == '}') {
            at += 1
            return members
        }
        while (true) {
            skipSpace()
            if (next() != '"') throw Malformed()
            val key = readString()
            skipSpace()
            take(':')
            val value = read(depth + 1)
            if (key in members) throw Malformed()
            members[key] = value
            if (isLast('}')) return members
        }
    }

    private fun readArray(depth: Int): List<Any?> {
        at += 1
        val values = mutableListOf<Any?>()
        skipSpace()
        if (next() == ']') {
            at += 1
            return values
        }
        while (true) {
            values += read(depth + 1)
            if (isLast(']')) return values
        }
    }

    /** Passes over the comma after a value, or over [end]. */
    private fun isLast(end: Char): Boolean {
        skipSpace()
        val isLast = next() == end
        take(if (isLast) end else ',')
        return isLast
    }

    private fun readString(): String {
        at += 1
        val out = StringBuilder()
        while (true) {
            val next = next()
            at += 1
            when {
                next == '"' -> return out.toString()
                next < ' ' -> throw Malformed()
                next != '\\' -> out.append(next)
                else -> readEscape(out)
            }
        }
    }

    private fun readEscape(out: StringBuilder) {
        val escape = next()
        at += 1
        if (escape != 'u') {
            out.append(escapes[escape] ?: throw Malformed())
            return
        }
        val first = readHex()
        if (first.isLowSurrogate()) throw Malformed()
        out.append(first)
        if (!first.isHighSurrogate()) return
        take('\\')
        take('u')
        val second = readHex()
        if (!second.isLowSurrogate()) throw Malformed()
        out.append(second)
    }

    private fun readHex(): Char {
        var code = 0
        repeat(4) {
            val digit = when (val next = next()) {
                in '0'..'9' -> next - '0'
                in 'a'..'f' -> next - 'a' + 10
                in 'A'..'F' -> next - 'A' + 10
                else -> throw Malformed()
            }
            code = code * 16 + digit
            at += 1
        }
        return code.toChar()
    }

    private fun readNumber(): Double {
        val digits = number.matchAt(text, at)?.value ?: throw Malformed()
        at += digits.length
        val value = digits.toDouble()
        // One that a double cannot hold. Readers differ in what they make of it.
        val isLost = value.isInfinite() || value == 0.0 && digits.substringBefore('e').substringBefore('E')
            .any { it in '1'..'9' }
        if (isLost) throw Malformed()
        return value
    }

    companion object {
        private const val MAX_DEPTH = 32
        private val words = mapOf("true" to true, "false" to false, "null" to null)
        private val escapes = mapOf(
            '"' to '"', '\\' to '\\', '/' to '/', 'b' to '\b', 'f' to '\u000c', 'n' to '\n', 'r' to '\r', 't' to '\t')
        private val number = Regex("-?(0|[1-9][0-9]*)(\\.[0-9]+)?([eE][+-]?[0-9]+)?")

        /**
         * The members of the object that [text] is, each a [Map], a [List], a [String], a [Double], a
         * [Boolean] or null. Null for text that is no object, for one with a key twice in any object
         * and for a number that a double cannot hold.
         */
        @Suppress("UNCHECKED_CAST")
        fun objectOf(text: String): Map<String, Any?>? = try {
            StrictJson(text).document() as? Map<String, Any?>
        } catch (_: Malformed) {
            null
        }

        /** Null also for bytes that are not valid UTF-8. */
        fun objectOf(bytes: ByteArray): Map<String, Any?>? = try {
            // A decoder made so reports what it cannot read, where String(bytes) puts U+FFFD.
            objectOf(Charsets.UTF_8.newDecoder().decode(ByteBuffer.wrap(bytes)).toString())
        } catch (_: CharacterCodingException) {
            null
        }
    }
}

/** A whole number within the limits, or null. */
internal fun Map<String, Any?>.whole(key: String, limits: LongRange): Long? =
    (this[key] as? Double)
        ?.takeIf { Math.floor(it) == it && it >= limits.first.toDouble() && it <= limits.last.toDouble() }?.toLong()

/** Lowercase hex of this many bytes, or null. */
internal fun Map<String, Any?>.hex(key: String, bytes: Int): String? =
    (this[key] as? String)?.takeIf { it.isHex(bytes) }

internal fun String.isHex(bytes: Int): Boolean = length == bytes * 2 && all { it in '0'..'9' || it in 'a'..'f' }
