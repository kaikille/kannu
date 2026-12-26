import KannuCore
import SwiftUI

/// The group's voice room, above its messages.
struct VoiceRoomBar: View {
    let voice: VoiceRoomModel
    let guests: GuestRoomsModel
    let groupID: String
    let canJoin: Bool

    private var isHere: Bool { voice.joinedGroupID == groupID }

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            HStack {
                Label("Voice room", systemImage: "waveform")
                    .font(.headline)
                if isHere { SpeakingMark("You are speaking", isOn: voice.isSpeaking) }
                Spacer()
                CallSoundButton(choices: voice.choices)
                if isHere {
                    VoiceRoomControls(voice: voice)
                } else {
                    // In a room they stand with its other buttons.
                    if voice.joinedGroupID == nil, guests.joinedGroupID == nil {
                        MuteButtons(choices: voice.choices).buttonStyle(.bordered)
                    }
                    GuestRoomLeavingButton(
                        "Join", ending: "End the room and join", guests: guests, isOn: canJoin
                    ) {
                        await voice.join(groupID: groupID)
                    }
                    .buttonStyle(.borderedProminent)
                    .disabled(voice.isJoining)
                }
            }
            if isHere {
                TalkingLine(choices: voice.choices)
                if voice.participants.isEmpty {
                    Text("Nobody else is here yet.")
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                }
                ForEach(voice.participants) { participant in
                    ParticipantRow(participant: participant) { voice.setVolume($0, of: participant.id) }
                }
            } else {
                if let seen = voice.seen[groupID] {
                    Text("In the room: \(seen.map(\.displayName).formatted(.list(type: .and)))")
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                }
                if canJoin, voice.joinedGroupID != nil {
                    Text("Joining here leaves the voice room you are in.")
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                } else if canJoin, guests.joinedGroupID != nil {
                    Text("Joining here leaves the guest room you are in.")
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                }
            }
        }
        .padding(.horizontal)
        .padding(.vertical, 8)
        .background(.bar)
    }
}

/// Mute, deafen, share the screen where the device can, and leave, wherever the room the device is in
/// is shown.
struct VoiceRoomControls: View {
    let voice: VoiceRoomModel

    var body: some View {
        HStack {
            MuteButtons(choices: voice.choices)
            if voice.canShareScreen {
                Button(
                    voice.isSharingScreen ? "Stop sharing" : "Share screen",
                    systemImage: "rectangle.inset.filled.and.person.filled"
                ) {
                    Task {
                        if voice.isSharingScreen {
                            await voice.stopScreenShare()
                        } else {
                            await voice.startScreenShare()
                        }
                    }
                }
                .labelStyle(.iconOnly)
                .tint(voice.isSharingScreen ? .green : nil)
                .help(voice.isSharingScreen ? "Stop sharing" : "Share screen")
            }
            Button("Leave", role: .destructive) {
                Task { await voice.leave() }
            }
        }
        .buttonStyle(.bordered)
    }
}

private struct ParticipantRow: View {
    let participant: VoiceRoomModel.Participant
    let setVolume: @MainActor (Int) -> Void

    var body: some View {
        HStack {
            Text(verbatim: participant.displayName)
            SpeakingMark("Speaking", isOn: participant.isSpeaking)
            Spacer()
            if participant.isSharingScreen {
                Label("Sharing a screen", systemImage: "rectangle.inset.filled.and.person.filled")
                    .labelStyle(.iconOnly)
                    .font(.footnote)
                    .foregroundStyle(.secondary)
            }
            VolumeButton(name: participant.displayName, volume: participant.volume, set: setVolume)
            if let link = participant.link {
                state(link)
                    .font(.footnote)
                    .foregroundStyle(
                        link == .failed && !participant.isConnectingAgain
                            ? AnyShapeStyle(.red) : AnyShapeStyle(.secondary))
            }
        }
    }

    private func state(_ link: CallLinkState) -> some View {
        if participant.isConnectingAgain { return Label("Connecting again", systemImage: "arrow.clockwise") }
        if link == .connected, participant.isDeafened { return Label("Deafened", systemImage: "headphones.slash") }
        if link == .connected, participant.isMuted { return Label("Muted", systemImage: "mic.slash") }
        return Label(link.text, systemImage: link.symbol)
    }
}
