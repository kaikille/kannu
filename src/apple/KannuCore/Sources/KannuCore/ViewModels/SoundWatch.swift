/// Tells speech from how loud each look at a sound finds it. A person counts as speaking for some
/// looks after the last loud one, so that the gaps between words do not show. Time is counted in
/// looks, so a device that slept has not been quiet meanwhile.
struct SpeechWatch {
    /// In decibels below the loudest there is. src/docs/design.md has the measurement.
    static let quietest = 45

    private let holds: Int
    /// The looks since the last loud one.
    private var quiet: Int

    init(holds: Int) {
        self.holds = holds
        quiet = holds
    }

    var isSpeaking: Bool { quiet < holds }

    mutating func look(_ loudness: Int?) {
        if let loudness, loudness <= Self.quietest { quiet = 0 } else if quiet < holds { quiet += 1 }
    }
}

/// What the looks at a connected link's sound say of the person at its other end.
struct SoundWatch {
    private var speech: SpeechWatch
    private let mutedAfter: Int
    private var packets = 0
    private var signs = 0
    /// The looks in a row that found no sound packet, and whether a sign arrived after the first.
    private var quiet = 0
    private var isAlive = false
    private(set) var isMuted = false

    init(speechHolds: Int, mutedAfter: Int) {
        speech = SpeechWatch(holds: speechHolds)
        self.mutedAfter = mutedAfter
    }

    var isSpeaking: Bool { speech.isSpeaking }

    mutating func look(_ sound: LinkSound) {
        // The loudness stands still while no packet arrives.
        let isNew = sound.packets != packets
        packets = sound.packets
        speech.look(isNew ? sound.loudness : nil)
        if isNew {
            quiet = 0
            isAlive = false
            isMuted = false
        } else {
            // Of a network that comes back, a sign can arrive a moment before the sound, so one
            // counts only from the next look on.
            isMuted = isMuted || (quiet >= mutedAfter && isAlive)
            isAlive = isAlive || (quiet > 0 && sound.signs > signs)
            if quiet < mutedAfter { quiet += 1 }
        }
        signs = sound.signs
    }
}
