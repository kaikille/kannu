package app.kannu.core.viewmodels

import app.kannu.core.calls.CallSound

/**
 * Tells speech from how loud each look at a sound finds it. A person counts as speaking for some
 * looks after the last loud one, so that the gaps between words do not show. Time is counted in
 * looks, so a phone that slept has not been quiet meanwhile.
 */
internal class SpeechWatch(private val holds: Int) {
    /** The looks since the last loud one. */
    private var quiet = holds

    val isSpeaking: Boolean get() = quiet < holds

    fun look(loudness: Int?) {
        if (loudness != null && loudness <= QUIETEST) quiet = 0 else if (quiet < holds) quiet += 1
    }

    companion object {
        /** In decibels below the loudest there is. src/docs/design.md has the measurement. */
        const val QUIETEST = 45
    }
}

/** What the looks at a connected link's sound say of the person at its other end. */
internal class SoundWatch(speechHolds: Int, private val mutedAfter: Int) {
    private val speech = SpeechWatch(speechHolds)
    private var packets = 0L
    private var signs = 0L

    /** The looks in a row that found no sound packet, and whether a sign arrived after the first. */
    private var quiet = 0
    private var isAlive = false

    val isSpeaking: Boolean get() = speech.isSpeaking
    var isMuted = false
        private set

    fun look(sound: CallSound) {
        // The loudness stands still while no packet arrives.
        val isNew = sound.packets != packets
        packets = sound.packets
        speech.look(sound.loudness.takeIf { isNew })
        if (isNew) {
            quiet = 0
            isAlive = false
            isMuted = false
        } else {
            // Of a network that comes back, a sign can arrive a moment before the sound, so one
            // counts only from the next look on.
            isMuted = isMuted || (quiet >= mutedAfter && isAlive)
            isAlive = isAlive || (quiet > 0 && sound.signs > signs)
            if (quiet < mutedAfter) quiet += 1
        }
        signs = sound.signs
    }
}
