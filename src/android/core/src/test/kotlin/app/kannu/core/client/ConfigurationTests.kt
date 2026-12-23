package app.kannu.core.client

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class ConfigurationTests {
    @Test fun onlyTheDeviceItselfCountsAsThisDevice() {
        assertTrue(KannuConfiguration.isOnThisDevice("ws://127.0.0.1:7777"))
        assertTrue(KannuConfiguration.isOnThisDevice("ws://localhost:7777"))
        assertFalse(KannuConfiguration.isOnThisDevice("ws://192.168.0.101:7777"))
        assertFalse(KannuConfiguration.isOnThisDevice("wss://relay.primal.net"))
        assertFalse(KannuConfiguration.isOnThisDevice("ws://127.0.0.1.example.org"))
        assertFalse(KannuConfiguration.isOnThisDevice("ws://example.org/localhost"))
    }
}
