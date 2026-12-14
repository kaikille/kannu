import KannuCore
import SwiftUI

/// The group's guest room, under its voice room: making one, its link, and who is in it.
struct GuestRoomBar: View {
    let guests: GuestRoomsModel
    let voice: VoiceRoomModel
    let groupID: String

    private var isHere: Bool { guests.joinedGroupID == groupID }

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            HStack {
                Label("Guest room", systemImage: "person.2.wave.2")
                    .font(.headline)
                Spacer()
                if isHere {
                    GuestRoomControls(guests: guests)
                } else if guests.open[groupID] != nil {
                    Button("Join") {
                        Task { await guests.join(groupID: groupID) }
                    }
                    .buttonStyle(.borderedProminent)
                    .disabled(guests.isWorking)
                } else {
                    Button("Make a guest room") {
                        Task { await guests.make(inGroup: groupID) }
                    }
                    .buttonStyle(.bordered)
                    .disabled(guests.isWorking)
                }
            }
            if let open = guests.open[groupID] {
                HStack {
                    Text(verbatim: open.link)
                        .font(.callout.monospaced())
                        .textSelection(.enabled)
                        .lineLimit(1)
                    Button("Copy link", systemImage: "doc.on.doc") { Clipboard.copy(open.link) }
                        .labelStyle(.iconOnly)
                        .buttonStyle(.borderless)
                        .help("Copy link")
                }
                if isHere {
                    Text("Whoever has the link can join until the room is ended.")
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                }
            }
            if isHere {
                if guests.room.participants.isEmpty {
                    Text("Nobody else is here yet.")
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                }
                ForEach(guests.room.participants) { participant in
                    GuestRow(participant: participant, room: guests.room)
                }
            } else if guests.joinedGroupID != nil {
                Text("Joining here leaves the guest room you are in.")
                    .font(.footnote)
                    .foregroundStyle(.secondary)
            } else if voice.joinedGroupID != nil {
                Text("Joining here leaves the voice room you are in.")
                    .font(.footnote)
                    .foregroundStyle(.secondary)
            }
        }
        .padding(.horizontal)
        .padding(.vertical, 8)
        .background(.bar)
    }
}

/// Mute, leave and end, wherever the guest room the device is in is shown.
struct GuestRoomControls: View {
    let guests: GuestRoomsModel

    var body: some View {
        HStack {
            Button(
                guests.room.isMuted ? "Unmute" : "Mute", systemImage: guests.room.isMuted ? "mic.slash.fill" : "mic.fill"
            ) {
                Task { await guests.room.setMuted(!guests.room.isMuted) }
            }
            .labelStyle(.iconOnly)
            .tint(guests.room.isMuted ? .red : nil)
            Button("Leave") {
                Task { await guests.leave() }
            }
            Button("End", role: .destructive) {
                Task { await guests.end() }
            }
            .help("End the room for everyone")
        }
        .buttonStyle(.bordered)
    }
}

private struct GuestRow: View {
    let participant: GuestRoomModel.Participant
    let room: GuestRoomModel

    var body: some View {
        HStack {
            Text(verbatim: participant.displayName)
                .lineLimit(1)
            if participant.isHost {
                Label("Member of the group", systemImage: "checkmark.seal.fill")
                    .labelStyle(.iconOnly)
                    .font(.footnote)
                    .foregroundStyle(.tint)
                    .help("Member of the group")
            }
            Spacer()
            Label(participant.link.text, systemImage: participant.link.symbol)
                .font(.footnote)
                .foregroundStyle(participant.link == .failed ? AnyShapeStyle(.red) : AnyShapeStyle(.secondary))
            if !participant.isHost {
                Button(
                    participant.isSilenced ? "Unmute guest" : "Mute guest",
                    systemImage: participant.isSilenced ? "speaker.slash.fill" : "speaker.wave.2.fill"
                ) {
                    Task { await room.setSilenced(!participant.isSilenced, device: participant.id) }
                }
                .labelStyle(.iconOnly)
                .tint(participant.isSilenced ? .red : nil)
                .help(participant.isSilenced ? "Unmute guest" : "Mute guest")
                Button("Remove guest", systemImage: "person.fill.xmark", role: .destructive) {
                    Task { await room.remove(participant.id) }
                }
                .labelStyle(.iconOnly)
                .help("Remove guest")
            }
        }
        .buttonStyle(.bordered)
    }
}
