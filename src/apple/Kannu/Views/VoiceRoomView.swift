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
            RoomLine {
                Label("Voice room", systemImage: "waveform")
                    .font(.headline)
                if isHere {
                    SpeakingMark("You are speaking", isOn: voice.isSpeaking)
                    RoomStateText(connection: voice.connection)
                }
            } buttons: {
                CallSoundButton(choices: voice.choices)
                if isHere {
                    VoiceRoomControls(voice: voice)
                } else if voice.joiningGroupID == groupID {
                    ProgressView()
                        .controlSize(.small)
                        .accessibilityLabel("Joining")
                    Button("Cancel") {
                        Task { await voice.leave() }
                    }
                    .buttonStyle(.bordered)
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
                PeopleList {
                    ForEach(voice.participants) { participant in
                        ParticipantRow(participant: participant) { voice.setVolume($0, of: participant.id) }
                    }
                }
            } else {
                if let seen = voice.seen[groupID] {
                    Text.inTheRoom(seen.map(\.displayName))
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
            if let mark = participant.mark {
                label(mark)
                    .font(.footnote)
                    .foregroundStyle(mark == .link(.failed) ? AnyShapeStyle(.red) : AnyShapeStyle(.secondary))
            }
        }
    }

    private func label(_ mark: VoiceRoomModel.Participant.Mark) -> some View {
        switch mark {
        case .connectingAgain: Label("Connecting again", systemImage: "arrow.clockwise")
        case .deafened: Label("Deafened", systemImage: "headphones.slash")
        case .muted: Label("Muted", systemImage: "mic.slash")
        case .link(let link): Label(link.text, systemImage: link.symbol)
        }
    }
}

/// A room's name and its buttons in its chat, on two lines where the map leaves the chat too narrow
/// for one.
struct RoomLine<Name: View, Buttons: View>: View {
    @ViewBuilder let name: Name
    @ViewBuilder let buttons: Buttons
    @State private var isNarrow = false

    var body: some View {
        let line = isNarrow ? AnyLayout(VStackLayout(alignment: .leading)) : AnyLayout(HStackLayout())
        line {
            HStack { name }
            if !isNarrow { Spacer() }
            HStack { buttons }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .onGeometryChange(for: Bool.self) { $0.size.width < 320 } action: { isNarrow = $0 }
    }
}

/// How the call in the room the device is in is, beside the room's name in its chat.
struct RoomStateText: View {
    let connection: RoomConnection

    var body: some View {
        Text(connection.text)
            .font(.footnote)
            .foregroundStyle(connection == .incomplete ? AnyShapeStyle(.red) : AnyShapeStyle(.secondary))
            .lineLimit(1)
    }
}

/// The rows of a room's people, which scroll once they are too many to stand above the messages.
struct PeopleList<Rows: View>: View {
    @ViewBuilder let rows: Rows
    @State private var height: CGFloat = 0

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 6) { rows }
                .onGeometryChange(for: CGFloat.self) { $0.size.height } action: { height = $0 }
        }
        .scrollBounceBehavior(.basedOnSize)
        .frame(height: min(height, 180))
    }
}
