package app.kannu.core.calls

import app.kannu.core.client.KannuError
import org.junit.Assert.assertEquals
import org.junit.Assert.assertThrows
import org.junit.Test

/** design.md, "The voice room": a device plays exactly one audio stream of a link. */
class RemoteDescriptionTests {
    private val session = listOf("v=0", "s=-", "a=group:BUNDLE 0 1")
    private val audio = listOf("m=audio 9 UDP/TLS/RTP/SAVPF 111", "a=mid:0", "a=rtpmap:111 opus/48000/2")
    private val audioStreams = listOf(
        "a=ssrc-group:FID 1111 2222", "a=ssrc:1111 cname:someone", "a=ssrc:2222 cname:someone")
    private val video = listOf(
        "m=video 9 UDP/TLS/RTP/SAVPF 96", "a=mid:1", "a=ssrc-group:FID 3333 4444", "a=ssrc:3333 cname:someone",
        "a=ssrc:4444 cname:someone")

    private fun description(vararg parts: List<String>, end: String = "\r\n") =
        parts.toList().flatten().joinToString("") { it + end }

    @Test fun theAudioSectionLosesItsStreamsAndTheVideoSectionKeepsThem() {
        assertEquals(
            description(session, audio, video),
            playingOneAudioStream(description(session, audio, audioStreams, video)))
        assertEquals(
            description(session, video, audio),
            playingOneAudioStream(description(session, video, audio, audioStreams)))
    }

    /** WebRTC reads such lines too. */
    @Test fun linesThatEndInALineFeedAloneAreReadTheSame() {
        assertEquals(
            description(session, audio, video, end = "\n"),
            playingOneAudioStream(description(session, audio, audioStreams, video, end = "\n")))
    }

    @Test fun aDescriptionWithoutStreamsStaysAsItIs() {
        for (description in listOf(description(session, audio, video), description(session, video), "", "none")) {
            assertEquals(description, playingOneAudioStream(description))
        }
    }

    @Test fun twoAudioSectionsAreRefused() {
        for (end in listOf("\r\n", "\n")) {
            val error = assertThrows(KannuError.Other::class.java) {
                playingOneAudioStream(description(session, audio, video, audio, end = end))
            }
            assertEquals(KannuError.Other("a description with more than one audio section"), error)
        }
    }
}
