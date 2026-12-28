import KannuCore
import SwiftUI

/// Opens the choices for the sound of calls, beside a room's buttons and before a join too.
struct CallSoundButton: View {
    let choices: CallChoicesModel
    @State private var isOpen = false

    var body: some View {
        Button("Sound", systemImage: "slider.horizontal.3") { isOpen = true }
            .labelStyle(.iconOnly)
            .buttonStyle(.bordered)
            .help("Microphone, speaker and keys")
            .popover(isPresented: $isOpen, arrowEdge: .bottom) {
                CallSoundView(choices: choices)
                    .onDisappear { choices.cancelPicking() }
            }
    }
}

/// The microphone, the speaker, and what of the microphone goes out.
private struct CallSoundView: View {
    let choices: CallChoicesModel

    var body: some View {
        Form {
            if choices.hasDevices {
                Section {
                    DevicePicker(
                        "Microphone", side: choices.microphone, problem: choices.microphone.problem(isMicrophone: true)
                    ) { choices.use(microphone: $0) }
                    DevicePicker(
                        "Speaker", side: choices.speaker, problem: choices.speaker.problem(isMicrophone: false)
                    ) { choices.use(speaker: $0) }
                }
            }
            if choices.hasKeys { PushToTalkSection(choices: choices) }
            if !choices.isPushToTalk { SpeechSection(choices: choices) }
            if CallChoicesModel.hasNoiseSwitch {
                Section {
                    Toggle(
                        "Noise suppression",
                        isOn: Binding(get: { choices.suppressesNoise }, set: { choices.setSuppressesNoise($0) }))
                }
            }
            if choices.hasKeys { MuteKeysSection(choices: choices) }
            Section {
                Toggle(
                    "Sounds when people come and go",
                    isOn: Binding(get: { choices.hasChimes }, set: { choices.setChimes($0) }))
            }
        }
        .formStyle(.grouped)
        #if os(macOS)
        .frame(width: 380)
        .fixedSize(horizontal: false, vertical: true)
        #else
        .presentationDetents([.medium])
        #endif
    }
}

private struct DevicePicker: View {
    let title: LocalizedStringKey
    let side: CallChoicesModel.Side
    let problem: LocalizedStringKey?
    let use: @MainActor (AudioDevice?) -> Void

    init(
        _ title: LocalizedStringKey, side: CallChoicesModel.Side, problem: LocalizedStringKey?,
        use: @escaping @MainActor (AudioDevice?) -> Void
    ) {
        self.title = title
        self.side = side
        self.problem = problem
        self.use = use
    }

    var body: some View {
        Picker(title, selection: Binding(get: { side.chosen }, set: { use($0) })) {
            Text("System default").tag(AudioDevice?.none)
            if let chosen = side.chosen, side.isMissing {
                Text("\(chosen.name) (not connected)").tag(AudioDevice?.some(chosen))
            }
            ForEach(side.present) { device in
                Text(verbatim: device.name).tag(AudioDevice?.some(device))
            }
        }
        if let problem {
            Text(problem)
                .font(.footnote)
                .foregroundStyle(.secondary)
        }
    }
}

private struct PushToTalkSection: View {
    let choices: CallChoicesModel

    var body: some View {
        Section {
            Toggle("Push to talk", isOn: Binding(get: { choices.isPushToTalk }, set: { choices.setPushToTalk($0) }))
            if choices.isPushToTalk || choices.pickingKey == .talk {
                KeyRow("Key", use: .talk, choices: choices)
            }
            if choices.isPushToTalk {
                LabeledContent("Heard after letting go") {
                    HStack {
                        Slider(
                            value: Binding(
                                get: { Double(choices.releaseDelay) / 100 },
                                set: { choices.setReleaseDelay(Int($0.rounded()) * 100) }),
                            in: 0...20
                        ) {
                            Text("Heard after letting go")
                        }
                        .labelsHidden()
                        .accessibilityValue(
                            Text(
                                Duration.milliseconds(choices.releaseDelay),
                                format: .units(allowed: [.seconds], width: .wide, fractionalPart: .show(length: 1))))
                        Text(
                            Duration.milliseconds(choices.releaseDelay),
                            format: .units(allowed: [.seconds], width: .narrow, fractionalPart: .show(length: 1))
                        )
                        .monospacedDigit()
                    }
                }
                Toggle(
                    "Sound when the key goes down",
                    isOn: Binding(get: { choices.hasKeyDownSound }, set: { choices.setKeyDownSound($0) }))
                Toggle(
                    "Sound when the key comes up",
                    isOn: Binding(get: { choices.hasKeyUpSound }, set: { choices.setKeyUpSound($0) }))
            }
        } footer: {
            if choices.isPushToTalk {
                Text("The others hear you only while you hold the key. While you are in a room, no other program gets it, and neither does Kannu's chat.")
                    .multilineTextAlignment(.leading)
                    .frame(maxWidth: .infinity, alignment: .leading)
            }
        }
    }
}

/// The keys that mute and deafen in a game too.
private struct MuteKeysSection: View {
    let choices: CallChoicesModel

    var body: some View {
        Section {
            KeyRow("Key to mute", use: .mute, choices: choices)
            KeyRow("Key to deafen", use: .deafen, choices: choices)
        } footer: {
            Text("They work in every program while you are in a room. In Kannu itself ⇧⌘M mutes and ⇧⌘D deafens.")
                .multilineTextAlignment(.leading)
                .frame(maxWidth: .infinity, alignment: .leading)
        }
    }
}

/// The key for one use: which it is, picking another, and that the system did not give it.
private struct KeyRow: View {
    let title: LocalizedStringKey
    let use: KeyUse
    let choices: CallChoicesModel

    init(_ title: LocalizedStringKey, use: KeyUse, choices: CallChoicesModel) {
        self.title = title
        self.use = use
        self.choices = choices
    }

    var body: some View {
        if choices.pickingKey == use {
            LabeledContent("Press the key to use") {
                Button("Cancel") { choices.cancelPicking() }
            }
            #if os(macOS)
            .background { KeyCatcher(choices: choices) }
            #endif
            if choices.isPickRefused {
                Label(
                    "That is the push-to-talk key. Press another one, or turn push to talk off first.",
                    systemImage: "exclamationmark.triangle"
                )
                .font(.footnote)
            }
        } else {
            let key = choices.key(for: use)
            LabeledContent(title) {
                Button { choices.pickKey(for: use) } label: {
                    key.map { Text(verbatim: $0.displayName) } ?? Text("Choose a key")
                }
                .help(key == nil ? "Choose a key" : "Choose another key")
                if key != nil, use != .talk {
                    Button("Remove the key", systemImage: "xmark.circle.fill") { choices.removeKey(for: use) }
                        .labelStyle(.iconOnly)
                        .buttonStyle(.borderless)
                        .help("Remove the key")
                }
            }
            if choices.refusedKeys.contains(use) {
                Label("macOS does not give Kannu this key. Choose another one.", systemImage: "exclamationmark.triangle")
                    .font(.footnote)
            }
        }
    }
}

private struct SpeechSection: View {
    let choices: CallChoicesModel

    var body: some View {
        Section {
            Toggle(
                "Find speech automatically",
                isOn: Binding(get: { choices.findsSpeech }, set: { choices.setFindsSpeech($0) }))
            if !choices.findsSpeech {
                LabeledContent("Send sound louder than") {
                    // The bar and the slider share one scale: quiet on the left, loud on the right.
                    Slider(
                        value: Binding(
                            get: { -Double(choices.quietest) }, set: { choices.setQuietest(-Int($0.rounded())) }),
                        in: -100...(-20)
                    ) {
                        Text("Send sound louder than")
                    }
                    .labelsHidden()
                    .accessibilityValue("\(choices.quietest) decibels below the loudest")
                }
            }
            LoudnessBar(gate: choices.sound.gate)
        } footer: {
            Text(rule).frame(maxWidth: .infinity, alignment: .leading)
        }
    }

    private var rule: LocalizedStringKey {
        if choices.findsSpeech { return "The others hear you only while you speak." }
        if choices.quietest >= CallChoicesModel.quietestRange.upperBound {
            return "The others hear everything your microphone picks up."
        }
        return "The others hear only what is louder than the slider."
    }
}

/// How loud the microphone is, and whether the sound goes out. It never opens the microphone.
private struct LoudnessBar: View {
    let gate: TalkGate

    var body: some View {
        TimelineView(.periodic(from: .now, by: 0.1)) { _ in
            let reading = gate.reading
            LabeledContent("Your microphone") {
                if let reading {
                    HStack {
                        ProgressView(value: Double(100 - min(max(reading.loudness, 20), 100)), total: 80)
                            .tint(reading.isOpen ? .green : .secondary)
                        Image(systemName: reading.isOpen ? "waveform" : "waveform.slash")
                            .foregroundStyle(reading.isOpen ? AnyShapeStyle(.green) : AnyShapeStyle(.secondary))
                            .accessibilityLabel(
                                reading.isOpen ? Text("Your sound goes out") : Text("Your sound does not go out"))
                    }
                } else {
                    Text("Shows while you are in a call with someone, unmuted").foregroundStyle(.secondary)
                }
            }
        }
    }
}

/// Mute and deafen, in a room and before a join.
struct MuteButtons: View {
    let choices: CallChoicesModel

    var body: some View {
        // Deafened, the microphone is closed too, and unmuting ends both.
        let isClosed = choices.isMicrophoneClosed
        Button(isClosed ? "Unmute" : "Mute", systemImage: isClosed ? "mic.slash.fill" : "mic.fill") {
            choices.switchMute()
        }
        .labelStyle(.iconOnly)
        .tint(isClosed ? .red : nil)
        .help(isClosed ? "Unmute" : "Mute")
        Button(
            choices.isDeafened ? "Undeafen" : "Deafen",
            systemImage: choices.isDeafened ? "headphones.slash" : "headphones"
        ) {
            choices.switchDeafen()
        }
        .labelStyle(.iconOnly)
        .tint(choices.isDeafened ? .red : nil)
        .help(choices.isDeafened ? "Hear the others again" : "Hear nobody, and nobody hears you")
    }
}

/// Shows beside a name that its person speaks. It keeps its place while they do not.
struct SpeakingMark: View {
    let title: LocalizedStringKey
    let isOn: Bool

    init(_ title: LocalizedStringKey, isOn: Bool) {
        self.title = title
        self.isOn = isOn
    }

    var body: some View {
        Label(title, systemImage: "waveform")
            .labelStyle(.iconOnly)
            .font(.footnote)
            .foregroundStyle(.green)
            .opacity(isOn ? 1 : 0)
            .accessibilityHidden(!isOn)
            .help(title)
    }
}

/// Which of the three push to talk is at, or that the person is deafened, and what is wrong with the
/// microphone and the speaker, in a room's bar.
struct TalkingLine: View {
    let choices: CallChoicesModel

    var body: some View {
        switch choices.talkState {
        case .deafened: line("Deafened: you hear nobody, and nobody hears you.", "headphones.slash")
        case .keyRefused:
            line("macOS does not give Kannu the push-to-talk key, so nobody hears you.", "exclamationmark.triangle")
        case .muted: line("You are muted.", "mic.slash")
        case .heard: line("The others hear you.", "waveform")
        case .hold(let key): line("Hold \(key.displayName) to talk.", "mic")
        case nil: EmptyView()
        }
        if let problem = choices.microphone.problem(isMicrophone: true) { line(problem, "exclamationmark.triangle") }
        if let problem = choices.speaker.problem(isMicrophone: false) { line(problem, "exclamationmark.triangle") }
    }

    private func line(_ text: LocalizedStringKey, _ symbol: String) -> some View {
        Label(text, systemImage: symbol)
            .font(.footnote)
            .foregroundStyle(.secondary)
    }
}

/// How loud this device plays a person: a button with the percent, which opens a slider.
struct VolumeButton: View {
    let name: String
    let volume: Int
    let set: @MainActor (Int) -> Void
    @State private var isOpen = false

    var body: some View {
        Button { isOpen = true } label: {
            Label {
                Text(volume, format: .percent).monospacedDigit()
            } icon: {
                Image(systemName: volume == 0 ? "speaker.slash" : "speaker.wave.2")
            }
            .font(.footnote)
        }
        .buttonStyle(.borderless)
        .accessibilityLabel("Volume of \(name)")
        .accessibilityValue(Text(volume, format: .percent))
        .help("Volume of \(name)")
        .popover(isPresented: $isOpen) {
            HStack {
                Slider(
                    value: Binding(get: { Double(volume) }, set: { set(Int($0.rounded())) }),
                    in: Double(CallChoicesModel.volumes.lowerBound)...Double(CallChoicesModel.volumes.upperBound), step: 5
                ) {
                    Text("Volume of \(name)")
                }
                .labelsHidden()
                .accessibilityValue(Text(volume, format: .percent))
                .frame(width: 200)
                Button { set(CallChoicesModel.normalVolume) } label: {
                    Text(CallChoicesModel.normalVolume, format: .percent)
                }
                .disabled(volume == CallChoicesModel.normalVolume)
            }
            .padding()
            .presentationCompactAdaptation(.popover)
        }
    }
}

#if os(macOS)
/// Takes the next key pressed in Kannu's window as the one asked for. Escape leaves it as it was.
private struct KeyCatcher: View {
    let choices: CallChoicesModel
    @State private var watch: Any?

    var body: some View {
        Color.clear
            .onAppear {
                watch = NSEvent.addLocalMonitorForEvents(matching: .keyDown) { event in
                    // With Command it is a shortcut of the app or the system, as to quit.
                    if event.modifierFlags.contains(.command) { return event }
                    if event.keyCode == 53 {
                        choices.cancelPicking()
                        return nil
                    }
                    // Tab, Return and Enter work the window, for one without a pointer.
                    guard let key = TalkKey(event) else { return event }
                    choices.pick(key)
                    return nil
                }
            }
            .onDisappear {
                watch.map(NSEvent.removeMonitor)
                watch = nil
            }
    }
}
#endif
