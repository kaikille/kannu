package app.kannu.core.calls

import app.kannu.core.client.KannuError

/**
 * Another device's session description as WebRTC gets it. The one audio section keeps no `a=ssrc`
 * or `a=ssrc-group` line: with them WebRTC holds the switch of the audio track for the announced
 * streams alone, and a sound under another number plays on. src/docs/design.md has the rule.
 *
 * Lines end where WebRTC ends them, at a line feed with or without a carriage return before it.
 */
internal fun playingOneAudioStream(description: String): String {
    var isAudio = false
    var audioSections = 0
    val lines = description.split('\n').filter { line ->
        if (line.startsWith("m=")) {
            isAudio = line.startsWith("m=audio")
            if (isAudio) audioSections++
        }
        !(isAudio && line.startsWith("a=ssrc"))
    }
    if (audioSections > 1) throw KannuError.Other("a description with more than one audio section")
    return lines.joinToString("\n")
}
