package app.kannu.core.location

import java.util.Locale
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.jsonObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * The events of a location share: the two in the group and the one on the relays, with the two
 * position events src/docs/map.md gives every platform, which Node made.
 */
class LocationSignalTests {
    private val share = "a1000000000000000000000000000001"
    private val key = "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"
    private val author = "f9308a019258c31049344f85f89d5229b531c845836f99b08601f113bce036f9"
    private val sent = 1_766_480_005L
    private val place = Position(60.169856, 24.938379, 12, 1_766_480_000)

    private val sealedPosition =
        "oKGio6SlpqeoqaqrnTodTibpOI5QSaW/Zg7i5EacdyGkjnpZqiIE6hDFVzvgQmnGnBpgCmawJrx6WLnIcC1wfFrgKk5xcikohkq0" +
            "zZScpU8QhcTA1MLfOK/u7JrtK4uE5eG5Ws5VHrqRum20r6QLiyOOr7u++yZwpajNCARwQY7+FbscD+/+hJR10m3lMZBf82KgNxd5" +
            "3qsyarH2qPmNS57w2qzd7Z3Vj+cUC+Y4P5GWSmA2oioLAk/ylsFXBt24IkaOHqKiVhl8oj93FBZs6UDxm83TfWDvaQQSlXLJxMgf" +
            "Q/iYzeF4xX3m+kdIcRIBmU35H+CcYn9iK2BfK53iH6lyUKdLjY1KRRMIsso70VWfmPqYysel6GpM15A="
    private val sealedEnd =
        "oKGio6SlpqeoqaqrnToZQyHpOMsQEOL/JQzi5EHReTCyl2JMvC4Gpl+LVSHyVmffjwJzHX+8JOgpWqPZZztmaELwOl5hfit+hFCl" +
            "kJScpU8QhcTA1MLfOK/u7JrtK4uE5eG5Ws5VHrqRum20r6QLiyOOr7u++yZwpajNCARwQY7+FbscD+/+hJR10m3lMZBf82KgNxd5" +
            "3qsyarH2qPmNS57w2qzd7Z3Vj+cUC+Y4P5GWSmA2oioLAk/ylsFXBt24IkaOHqKiVhl8oj93FBZs6UDxm83TfWDvaQQSlXLJxMgf" +
            "Q/iYzeF4xX3m+kdIcRIBmU35H+CcYn9iK2BfK53iH6lyUKdLjY1KRRMIsg9o82mGapdkW8SNe6aBqmU="
    private val positionJson = """{"content":"$sealedPosition","created_at":1766480005,"id":"b672e529a87f8f5662""" +
        """56a1020a909d9d6697a140e5236c18f31b811e32bae78b","kind":34830,"pubkey":"$author","sig":"63e7c45612a53f""" +
        """568cd26a1a90f8ad8d37efae0776b7b3b25650317f28a7c0fc4e14910f72c6e0ca90d80e03c243165afb7647127ad01fe72710""" +
        """09ee22274aa7","tags":[["d","position"],["expiration","1766566405"]]}"""
    private val closingJson = """{"content":"$sealedEnd","created_at":1766480006,"id":"ed7fa35d4745c04a9bb19a7702""" +
        """50d149885ea01b66732b5b7bd4f6ab30a2f7d4","kind":34830,"pubkey":"$author","sig":"d5818f186909e8228c7fd1""" +
        """75468032758ad0d4a667c73fe89d13af7eaa63f2d278dcb945ff4ec0555dcebfa9718229746c7271bfc33f5bdec836a4719d9""" +
        """06707","tags":[["d","position"],["expiration","1766566406"]]}"""

    private fun numberedKey(number: Int) = PositionKey.fromSecretHex("%064x".format(number))!!

    private fun event(json: String) = PositionEvent.of(Json.parseToJsonElement(json).jsonObject)

    /** Gives an event the id and the signature of what it holds, whatever that is. */
    private fun PositionEvent.signedAgain(by: PositionKey = numberedKey(3), extra: ByteArray = ByteArray(32)): PositionEvent {
        val tags = tags.joinToString(",") { tag -> tag.joinToString(",", "[", "]") { "\"$it\"" } }
        val hash = LocationCrypto.sha256("[0,\"$pubkey\",$createdAt,$kind,[$tags],\"$content\"]")
        return copy(id = hash.toHex(), sig = by.signature(hash, extra).toHex())
    }

    /** A position's event around any bytes, filled up with spaces. */
    private fun holding(bytes: ByteArray, length: Int = PositionEvent.TEXT_BYTES): PositionEvent {
        val text = bytes.copyOf(length).also { it.fill(' '.code.toByte(), minOf(bytes.size, length), length) }
        val content = LocationCrypto.seal(text, key.hexBytes(), author.hexBytes()).base64()
        val tags = listOf(listOf("d", "position"), listOf("expiration", "${sent + 86400}"))
        return PositionEvent("", author, sent, 34830, tags, content, "").signedAgain()
    }

    private fun holding(text: String, length: Int = PositionEvent.TEXT_BYTES) = holding(text.toByteArray(), length)

    private fun textOf(event: PositionEvent) =
        String(LocationCrypto.open(event.content.base64Bytes()!!, key.hexBytes(), event.pubkey.hexBytes())!!)

    private fun made(position: Position?) = PositionEvent.make(position, numberedKey(3), key, sent)!!

    /** Fields that only a later version knows. */
    private val unknown = listOf(
        """"a":1,"b":{"a":1},"c":[{"a":1},{"a":1}]""",
        // Inside 32 objects and lists, the event among them.
        "\"a\":" + "[".repeat(31) + "1" + "]".repeat(31),
        "\"a\":\"\u007f \u0080 \u07ff \u0800 \ud7ff \uffff \ud800\udc00 \udbff\udfff\"",
        """"a":"\u00e4 \ud83d\udccd \" \\ \/ \b\f\n\r\t"""",
    )

    /** Fields that no reader takes. */
    private val unreadable = listOf(
        """"v":1""", """"\u0076":1""", """"a":1,"a":1""", """"a":{"b":1,"b":2}""", """"a":[1,{"b":[{"c":1,"c":2}]}]""",
        """"a":1e999""", """"a":[{"b":-1e999}]""", """"a":1e-999""",
        "\"a\":" + "[".repeat(32) + "1" + "]".repeat(32),
        """"a":"\ud800"""", """"a":"\udc00"""", """"a":"\ud800\u0041"""", """"a":"\x"""", """"a":"\u00g0"""",
        "\"a\":\"\n\"", """"a":01""", """"a":1.""", """"a":.5""", """"a":+1""", """"a":NaN""", """"a":tru""", """"a":1,""",
        """"a":[1,]""", """"a" 1""", """a:1""",
    )

    /** Bytes in a string that are not valid UTF-8. */
    private val broken = listOf(
        "80", "c3", "c328", "c1bf", "e09fbf", "e28228", "eda080", "f08fbfbf", "f4908080", "f5808080")

    private val on = """{"at":1,"author":"$author","key":"$key","share":"$share","v":1"""
    private val off = """{"share":"$share","v":1"""

    @Test
    fun aNoticeIsWrittenAsTheSpecHasIt() {
        val on = LocationShareNotice.On(share, 1_766_480_000_000, author, key, 1_766_483_600)
        assertEquals(4840, on.kind)
        assertEquals(
            """{"at":1766480000000,"author":"$author","key":"$key","share":"$share","until":1766483600,"v":1}""",
            on.content())
        val open = on.copy(until = null)
        assertEquals(
            """{"at":1766480000000,"author":"$author","key":"$key","share":"$share","v":1}""", open.content())
        val off = LocationShareNotice.Off(share)
        assertEquals(4841, off.kind)
        assertEquals("""{"share":"$share","v":1}""", off.content())
        for (notice in listOf(on, open, off))
            assertEquals(notice, LocationShareNotice.parse(notice.kind, notice.content()))
    }

    @Test
    fun aNoticeIsReadInAnyOrderAndWithFieldsNobodyKnows() {
        assertEquals(
            LocationShareNotice.Off(share),
            LocationShareNotice.parse(4841, """{ "v" : 1, "later":[1],"share":"$share"}"""))
        for (fields in unknown) {
            assertNotNull(fields, LocationShareNotice.parse(4840, "$on,$fields}"))
            assertNotNull(fields, LocationShareNotice.parse(4841, "$off,$fields}"))
        }
    }

    @Test
    fun aNoticeWithAKeyTwiceOrBrokenTextIsIgnored() {
        for (fields in unreadable) {
            assertNull(fields, LocationShareNotice.parse(4840, "$on,$fields}"))
            assertNull(fields, LocationShareNotice.parse(4841, "$off,$fields}"))
        }
    }

    @Test
    fun aNoticeOfMoreThanAKilobyteIsIgnored() {
        for (notice in listOf(
            LocationShareNotice.On(share, 1, "1".repeat(64), "2".repeat(64)), LocationShareNotice.Off(share))) {
            val start = notice.content().dropLast(1) + ",\"later\":\""
            val whole = start + "x".repeat(1024 - start.length - 2) + "\"}"
            assertEquals(notice, LocationShareNotice.parse(notice.kind, whole))
            assertNull(LocationShareNotice.parse(notice.kind, whole.replaceFirst("x", "xx")))
            // As long in characters, and longer in bytes.
            assertNull(LocationShareNotice.parse(notice.kind, whole.replaceFirst("x", "ä")))
        }
    }

    @Test
    fun aMalformedNoticeIsIgnored() {
        val a = "\"$author\""
        val k = "\"$key\""
        val s = "\"$share\""
        fun on(at: String, author: String, key: String, share: String, rest: String = ",\"v\":1") =
            "{\"at\":$at,\"author\":$author,\"key\":$key,\"share\":$share$rest}"
        assertNotNull(LocationShareNotice.parse(4840, on("1", a, k, s)))
        assertNotNull(LocationShareNotice.parse(4840, on("9007199254740991", a, k, s)))
        // Another phone's fast clock can push at past the share's end.
        assertNotNull(LocationShareNotice.parse(4840, on("5000", a, k, s, ",\"until\":4,\"v\":1")))

        val malformed = listOf(
            "", "[]", "not json", on("-1", a, k, s), on("1.5", a, k, s), on("9007199254740992", a, k, s),
            on("\"1\"", a, k, s), on("1", a.replaceFirst('f', 'F'), k, s), on("1", a.dropLast(2) + "\"", k, s),
            on("1", a, k.dropLast(2) + "\"", s), on("1", a, "null", s), on("1", a, k, k), on("1", a, k, "7"),
            on("1", a, k, s, ""), on("1", a, k, s, ",\"v\":2"), on("1", a, k, s, ",\"v\":\"1\""),
            on("1", a, k, s, ",\"until\":-1,\"v\":1"), on("1", a, k, s, ",\"until\":1.5,\"v\":1"),
            on("1", a, k, s, ",\"until\":\"1\",\"v\":1"), on("1", a, k, s, ",\"until\":null,\"v\":1"),
            """{"author":$a,"key":$k,"share":$s,"v":1}""", """{"at":1,"key":$k,"share":$s,"v":1}""",
            """{"at":1,"author":$a,"share":$s,"v":1}""", """{"at":1,"author":$a,"key":$k,"v":1}""",
        )
        for (content in malformed) assertNull(content, LocationShareNotice.parse(4840, content))
        for (content in listOf("""{"v":1}""", """{"share":"a1","v":1}""", """{"share":$s,"v":2}"""))
            assertNull(content, LocationShareNotice.parse(4841, content))
        assertNull(LocationShareNotice.parse(4842, on("1", a, k, s)))
    }

    @Test
    fun theTwoEventsOfTheSpecOpen() {
        val position = event(positionJson)!!
        assertTrue(position.isSound)
        assertEquals(sent + 86400, position.expiration)
        assertEquals(OpenedPosition(place), position.open(key))
        assertEquals(positionJson, position.json().toString())

        val closing = event(closingJson)!!
        assertTrue(closing.isSound)
        assertEquals(sent + 1 + 86400, closing.expiration)
        assertEquals(OpenedPosition(null), closing.open(key))
        assertEquals(closingJson, closing.json().toString())
    }

    @Test
    fun theTwoEventsOfTheSpecAreMadeByteForByte() {
        val nonce = "a0a1a2a3a4a5a6a7a8a9aaab".hexBytes()
        for ((position, at, json) in listOf(
            Triple(place, sent, positionJson), Triple(null, sent + 1, closingJson))) {
            val made = PositionEvent.make(position, numberedKey(3), key, at)!!
            val content = LocationCrypto.seal(textOf(made).toByteArray(), key.hexBytes(), author.hexBytes(), nonce)
            assertEquals(json, made.copy(content = content.base64()).signedAgain().json().toString())
        }
    }

    @Test
    fun aPositionIsMadeAsTheSpecHasIt() {
        val event = made(place)
        assertEquals(author, event.pubkey)
        assertEquals(sent, event.createdAt)
        assertEquals(34830L, event.kind)
        assertEquals(listOf(listOf("d", "position"), listOf("expiration", "1766566405")), event.tags)
        assertEquals(
            """{"acc":12,"lat":60.169856,"lon":24.938379,"ts":1766480000,"v":1}""".padEnd(256), textOf(event))
        assertEquals("""{"end":true,"v":1}""".padEnd(256), textOf(made(null)))
        assertTrue(event.isSound)
        assertEquals(OpenedPosition(place), event.open(key))
        assertEquals("[\"EVENT\",${event.json()}]", event.frame())
        // Twelve bytes made anew for each event.
        assertNotEquals(event.content.take(16), made(place).content.take(16))
    }

    @Test
    fun theSizeDoesNotTellAPositionFromAnEnd() {
        for (position in listOf(place, Position(-89.123456, -179.123456, 100_000, sent), null))
            assertEquals(380, made(position).content.length)
    }

    @Test
    fun numbersHaveAPointAndNoExponentInEveryLanguage() {
        val before = Locale.getDefault()
        try {
            for (language in listOf(Locale.ROOT, Locale.forLanguageTag("fi-FI"), Locale.forLanguageTag("ar-EG"))) {
                Locale.setDefault(language)
                for ((position, start) in listOf(
                    Position(0.00001, -0.000001, 0, sent) to """{"acc":0,"lat":0.00001,"lon":-0.000001,"ts":""",
                    Position(-0.0000001, 0.0, 5, sent) to """{"acc":5,"lat":0,"lon":0,"ts":""",
                    Position(-33.5, 180.0, 5, sent) to """{"acc":5,"lat":-33.5,"lon":180,"ts":""",
                    Position(1.23456789, -100.1, 5, sent) to """{"acc":5,"lat":1.234568,"lon":-100.1,"ts":""",
                    Position(60.0, -179.9999996, 5, sent) to """{"acc":5,"lat":60,"lon":-180,"ts":""")) {
                    val event = made(position)
                    assertEquals("""$start$sent,"v":1}""".padEnd(256), textOf(event))
                    val opened = event.open(key)!!.position!!
                    assertEquals(position.latitude, opened.latitude, 0.0000005)
                    assertEquals(position.longitude, opened.longitude, 0.0000005)
                }
                assertEquals(OpenedPosition(place), event(positionJson)!!.open(key))
                assertTrue(made(place).isSound)
            }
        } finally {
            Locale.setDefault(before)
        }
    }

    @Test
    fun aPositionThatIsNotSoundIsNeverSent() {
        fun isSent(latitude: Double, longitude: Double, accuracy: Long = 5, measuredAt: Long = sent) =
            PositionEvent.make(Position(latitude, longitude, accuracy, measuredAt), numberedKey(3), key, sent) != null
        assertTrue(isSent(90.0, 180.0, 100_000))
        assertTrue(isSent(-90.0, -180.0, 0))
        assertFalse(isSent(90.1, 0.0))
        assertFalse(isSent(-90.1, 0.0))
        assertFalse(isSent(0.0, 180.1))
        assertFalse(isSent(0.0, -180.1))
        assertFalse(isSent(Double.NaN, 0.0))
        // A phone that does not know its accuracy gives a negative one.
        assertFalse(isSent(0.0, 0.0, -1))
        assertFalse(isSent(0.0, 0.0, 100_001))
        assertTrue(isSent(0.0, 0.0, measuredAt = sent - 3600))
        assertFalse(isSent(0.0, 0.0, measuredAt = sent - 3601))
    }

    @Test
    fun aPositionTheSatellitesDateLaterIsOfTheTimeItIsSent() {
        assertEquals(sent, made(Position(1.5, 2.5, 5, sent + 30)).open(key)!!.position!!.measuredAt)
    }

    @Test
    fun anEventChangedOnItsWayIsNotSound() {
        fun String.changed(at: Int) = replaceRange(at, at + 1, if (this[at] == 'a') "b" else "a")
        val sound = made(place)
        assertTrue(sound.isSound)
        assertFalse(sound.copy(content = sound.content.changed(40)).isSound)
        assertFalse(sound.copy(createdAt = sent + 1).isSound)
        assertFalse(sound.copy(id = sound.id.changed(0)).isSound)
        assertFalse(sound.copy(sig = sound.sig.changed(0)).isSound)
        // Whole, but signed by another key than it names, and one that names no key at all.
        assertFalse(sound.signedAgain(numberedKey(4)).isSound)
        assertFalse(sound.copy(pubkey = "f".repeat(64)).signedAgain().isSound)
    }

    @Test
    fun anEventOfAnotherShapeIsNotSound() {
        fun with(change: (PositionEvent) -> PositionEvent) = change(made(place)).signedAgain()
        fun expiring(at: String) = with { it.copy(tags = listOf(it.tags[0], listOf("expiration", at))) }
        assertTrue(with { it }.isSound)
        assertTrue(expiring("${sent + 86400}").isSound)

        assertFalse(with { it.copy(kind = 34831) }.isSound)
        assertFalse(with { it.copy(tags = it.tags + listOf(listOf("t", "x"))) }.isSound)
        assertFalse(with { it.copy(tags = it.tags.take(1)) }.isSound)
        assertFalse(with { it.copy(tags = emptyList()) }.isSound)
        assertFalse(with { it.copy(tags = listOf(listOf("d", "place"), it.tags[1])) }.isSound)
        assertFalse(with { it.copy(tags = it.tags.reversed()) }.isSound)
        // A relay can change a tag and leave the id and the signature as they were.
        val whole = made(place)
        assertFalse(whole.copy(tags = listOf(listOf("d", "place"), whole.tags[1])).isSound)
        // Any other day's end would tell something of the share's.
        for (at in listOf("${sent + 86399}", "${sent + 86401}", "0${sent + 86400}", "", "9".repeat(20)))
            assertFalse(at, expiring(at).isSound)
        assertFalse(holding("""{"end":true,"v":1}""", 258).isSound)
        assertFalse(holding("""{"end":true,"v":1}""", 200).isSound)
    }

    @Test
    fun anEventOpensOnlyUnderItsShare() {
        assertNull(made(place).open("f" + key.drop(1)))
        // Another share's author under the same key: the event names it, the encryption does not.
        val moved = made(place).copy(pubkey = numberedKey(4).publicKey).signedAgain(numberedKey(4))
        assertTrue(moved.isSound)
        assertNull(moved.open(key))
    }

    @Test
    fun theTextIsReadInAnyOrderAndWithFieldsNobodyKnows() {
        assertEquals(
            OpenedPosition(Position(1.5, 2.0, 5, sent)),
            holding("""{"v":1,"ts":$sent,"speed":{"kmh":[4]},"lon":2,"acc":5,"lat":1.5}""").open(key))
        assertEquals(
            OpenedPosition(null), holding("""{"acc":5,"end":true,"lat":1.5,"lon":2,"ts":$sent,"v":1}""").open(key))
        assertEquals(OpenedPosition(null), holding("""{"end":true,"lat":"x","v":1}""").open(key))
        for (fields in unknown)
            assertEquals(fields, OpenedPosition(null), holding("""{"end":true,"v":1,$fields}""").open(key))
    }

    @Test
    fun aTextWithAKeyTwiceOrBrokenIsIgnored() {
        for (fields in unreadable) assertNull(fields, holding("""{"end":true,"v":1,$fields}""").open(key))
        for (bytes in broken) {
            val text = """{"end":true,"v":1,"a":"""".toByteArray() + bytes.hexBytes() + "\"}".toByteArray()
            assertNull(bytes, holding(text).open(key))
        }
    }

    @Test
    fun aMalformedTextIsIgnored() {
        fun text(acc: String = "5", lat: String = "1.5", lon: String = "2", ts: Long = sent, v: String = "1") =
            """{"acc":$acc,"lat":$lat,"lon":$lon,"ts":$ts,"v":$v}"""
        assertNotNull(holding(text()).open(key))
        assertNotNull(holding(text(lat = "1.5e-3", lon = "2E1")).open(key))
        assertNotNull(holding(text(ts = sent - 3600)).open(key))
        val malformed = listOf(
            "", "[]", text(lat = "90.1"), text(lon = "-180.1"), text(acc = "-1"), text(acc = "100001"), text(acc = "5.5"),
            text(lat = "\"1.5\""), text(lat = "null"), text(v = "2"), text(ts = sent + 1), text(ts = sent - 3601),
            """{"lat":1.5,"lon":2,"ts":$sent,"v":1}""", """{"acc":5,"lon":2,"ts":$sent,"v":1}""",
            """{"acc":5,"lat":1.5,"ts":$sent,"v":1}""", """{"acc":5,"lat":1.5,"lon":2,"v":1}""",
            """{"acc":5,"lat":1.5,"lon":2,"ts":$sent}""", """{"end":false,"v":1}""", """{"end":1,"v":1}""",
            """{"end":null,"v":1}""", """{"acc":5,"end":false,"lat":1.5,"lon":2,"ts":$sent,"v":1}""",
            """{"end":true,"v":2}""",
        )
        for (each in malformed) {
            assertTrue(holding(each).isSound)
            assertNull(each, holding(each).open(key))
        }
        // Lengths that Base64 writes with as many characters as the right one.
        for (length in listOf(255, 257)) {
            assertTrue(holding(text(), length).isSound)
            assertNull(holding(text(), length).open(key))
        }
    }

    @Test
    fun aRelayIsAskedForTheNewestOfEachAuthor() {
        assertEquals(
            """["REQ","kannu",{"#d":["position"],"authors":["aa","bb"],"kinds":[34830]}]""",
            PositionEvent.request("kannu", listOf("aa", "bb")))
    }

    @Test
    fun nothingALogCouldKeepNamesASecretOrAPlace() {
        val notice = LocationShareNotice.On(share, 1, author, key)
        assertFalse(key in "$notice ${made(place)} $place ${OpenedPosition(place)} ${numberedKey(3)}")
        assertFalse("60" in "$place ${OpenedPosition(place)}")
        assertFalse(numberedKey(3).secretHex in "${numberedKey(3)}")
    }
}
