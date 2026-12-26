package app.kannu.core.calls

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class CallSignalTests {
    private val session = "00000000000000a0"
    private val bob = CallPeer("bob", "00000000000000b0")
    private val link = "00000000000000f1"

    @Test fun signalsSurviveTheirWireFormat() {
        val signals = listOf(
            CallSignal.Join, CallSignal.Leave, CallSignal.Offer(bob, link, "v=0\r\na=x\r\n"),
            CallSignal.Answer(bob, link, "v=0\r\n"), CallSignal.Here(true, CallSignal.MAX_NUMBER))
        for (signal in signals) {
            assertEquals(session to signal, CallSignal.parse(signal.kind, signal.content(session)))
        }
        assertEquals(listOf(4810, 4811, 4812, 4813, 4814), signals.map { it.kind })
    }

    /** The bytes the other platforms write, field by field. */
    @Test fun theWireFormatIsThatOfTheDesign() {
        assertEquals("""{"session":"$session","v":1}""", CallSignal.Join.content(session))
        assertEquals(
            """{"link":"$link","sdp":"v=0\r\n","session":"$session",""" +
                """"to":{"account":"bob","session":"00000000000000b0"},"v":1}""",
            CallSignal.Offer(bob, link, "v=0\r\n").content(session))
        assertEquals(
            """{"deafened":true,"n":7,"session":"$session","v":1}""", CallSignal.Here(true, 7).content(session))
    }

    @Test fun aSignOfLifeSaysBothOfItsFields() {
        fun parsed(fields: String) = CallSignal.parse(CallSignal.HERE_KIND, """{$fields"session":"$session","v":1}""")
        assertEquals(session to CallSignal.Here(false, 1), parsed(""""deafened":false,"n":1,"""))
        for (fields in listOf(
            "", """"deafened":true,""", """"n":1,""", """"deafened":"true","n":1,""", """"deafened":1,"n":1,""",
            """"deafened":true,"n":"1",""", """"deafened":true,"n":0,""", """"deafened":true,"n":-1,""",
            """"deafened":true,"n":1.5,""", """"deafened":true,"n":9007199254740992,""",
            """"deafened":null,"n":1,""")) {
            assertNull(fields, parsed(fields))
        }
    }

    @Test fun whatIsNotASignalIsIgnored() {
        val join = CallSignal.JOIN_KIND
        val offer = CallSignal.OFFER_KIND
        assertNull(CallSignal.parse(9, """{"session":"$session","v":1}"""))
        assertNull(CallSignal.parse(join, """{"session":"$session","v":2}"""))
        assertNull(CallSignal.parse(join, """{"session":"$session","v":"1"}"""))
        assertNull(CallSignal.parse(join, """{"session":"$session"}"""))
        assertNull(CallSignal.parse(join, """{"session":"00000000000000A0","v":1}"""))
        assertNull(CallSignal.parse(join, """{"session":"a0","v":1}"""))
        assertNull(CallSignal.parse(join, """{"session":1000000000000000,"v":1}"""))
        assertNull(CallSignal.parse(join, "not json"))
        assertNull(CallSignal.parse(join, "[]"))
        assertNull(CallSignal.parse(join, "[".repeat(100_000)))
        assertNull(CallSignal.parse(offer, """{"session":"$session","v":1}"""))
        assertNull(CallSignal.parse(offer, CallSignal.Offer(bob, link, "").content(session)))
        assertNull(CallSignal.parse(offer, CallSignal.Offer(bob, "f1", "v=0").content(session)))
        assertNull(CallSignal.parse(offer, CallSignal.Offer(bob.copy(accountId = ""), link, "v=0").content(session)))
        // A field that a later version adds changes nothing.
        assertEquals(session to CallSignal.Join, CallSignal.parse(join, """{"new":[1],"session":"$session","v":1}"""))
    }

    @Test fun aDescriptionHasAtMost32768Bytes() {
        fun parsed(sdp: String) =
            CallSignal.parse(CallSignal.OFFER_KIND, CallSignal.Offer(bob, link, sdp).content(session))
        assertTrue(parsed("a".repeat(32_768)) != null)
        assertNull(parsed("a".repeat(32_769)))
        assertNull(parsed("ä".repeat(16_385)))
    }

    @Test fun anIdIsSixteenLowercaseHexDigits() {
        repeat(200) { assertTrue(CallSignal.isId(CallSignal.randomId())) }
        assertEquals(200, List(200) { CallSignal.randomId() }.toSet().size)
    }

    @Test fun theSmallerAccountIsTheLowerDeviceAndThenTheSmallerSession() {
        assertTrue(CallPeer("a", "f") < CallPeer("b", "0"))
        assertTrue(CallPeer("a", "0") < CallPeer("a", "f"))
        assertTrue(CallPeer("9f", "0") < CallPeer("a0", "0"))
    }
}
