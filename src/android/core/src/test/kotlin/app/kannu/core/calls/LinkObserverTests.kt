package app.kannu.core.calls

import kotlinx.coroutines.channels.Channel
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.webrtc.IceCandidate
import org.webrtc.PeerConnection.IceGatheringState

class LinkObserverTests {
    private val observer = LinkObserver("link", Channel(Channel.UNLIMITED))

    @Test fun aGatheringWithoutAnAddressHasNotEnded() {
        observer.onIceGatheringChange(IceGatheringState.COMPLETE)
        assertFalse(observer.gathered.isCompleted)

        observer.onIceCandidate(IceCandidate("0", 0, "candidate:1 1 udp 1 192.0.2.1 9 typ host"))
        assertFalse(observer.gathered.isCompleted)
        observer.onIceGatheringChange(IceGatheringState.COMPLETE)
        assertTrue(observer.gathered.isCompleted)
    }
}
