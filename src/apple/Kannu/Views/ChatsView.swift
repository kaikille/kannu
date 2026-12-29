import KannuCore
import SwiftUI

struct ChatsView: View {
    let account: Account
    let service: any ChatService
    let session: SessionModel
    @State private var list: ChatListModel
    @State private var voice: VoiceRoomModel
    @State private var guests: GuestRoomsModel
    @State private var connection: ConnectionModel
    @State private var selection: Chat.ID?
    @State private var columns = NavigationSplitViewVisibility.automatic
    @Environment(\.horizontalSizeClass) private var sizeClass
    @State private var showsNewGroup = false
    @State private var showsProfile = false

    init(account: Account, service: any ChatService, session: SessionModel) {
        self.account = account
        self.service = service
        self.session = session
        _list = State(
            initialValue: ChatListModel(account: account, service: service) {
                await session.endShares(beforeAccepting: $0)
            })
        _connection = State(
            initialValue: ConnectionModel(
                service: service, cameBack: { Task { await session.resumeShares() } }))
        let voice = VoiceRoomModel(account: account, service: service, choices: session.choices)
        _voice = State(initialValue: voice)
        _guests = State(
            initialValue: GuestRoomsModel(
                account: account, service: service, voice: voice,
                room: GuestRoomModel(choices: session.choices, relays: session.guestRelays)))
    }

    var body: some View {
        @Bindable var list = list
        @Bindable var voice = voice
        @Bindable var guests = guests
        @Bindable var guestRoom = guests.room
        let roomBar = RoomBar(voice: voice, guests: guests, chats: list.chats, selection: $selection)
        // Narrow, the chat covers the list, and a person may hide the list too.
        let isListHidden = sizeClass == .compact || columns == .detailOnly
        NavigationSplitView(columnVisibility: $columns) {
            List(selection: $selection) {
                if connection.isLost { ConnectionLine().selectionDisabled() }
                if let setup = session.pendingSetup {
                    Label(setup.text, systemImage: "arrow.triangle.2.circlepath")
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                        .selectionDisabled()
                }
                if !list.invitations.isEmpty {
                    Section("Invitations") {
                        ForEach(list.invitations) { invitation in
                            InvitationRow(invitation: invitation, list: list)
                                .selectionDisabled()
                        }
                    }
                }
                Section {
                    ForEach(list.chats) { chat in
                        ChatRow(chat: chat, voice: voice).tag(chat.id)
                    }
                }
            }
            .overlay {
                if !list.isLoaded {
                    ProgressView()
                } else if list.chats.isEmpty && list.invitations.isEmpty {
                    ContentUnavailableView(
                        "No chats yet", systemImage: "bubble.left.and.bubble.right",
                        description: Text("Create a group, or give someone your public key so they can invite you."))
                }
            }
            .safeAreaInset(edge: .bottom) { roomBar }
            .navigationTitle("Chats")
            .navigationSplitViewColumnWidth(min: 280, ideal: 320)
            .toolbar {
                ToolbarItem {
                    Button("Your key", systemImage: "person.crop.circle") { showsProfile = true }
                }
                ToolbarItem(placement: .primaryAction) {
                    Button("New group", systemImage: "square.and.pencil") { showsNewGroup = true }
                }
            }
        } detail: {
            if let selection {
                ConversationView(
                    account: account, groupID: selection, service: service, voice: voice, guests: guests,
                    connection: connection, closing: session.closing, roomBar: isListHidden ? roomBar : nil)
                    .id(selection)
            } else {
                ContentUnavailableView("Pick a chat", systemImage: "bubble.left")
            }
        }
        .sharingBar()
        .onChange(of: selection) { session.choices.hasOpenChat = selection != nil }
        .onDisappear { session.choices.hasOpenChat = false }
        .task { await list.observe() }
        .task { await connection.observe() }
        .task { await session.choices.observe() }
        .task { await session.closing.run { await voice.observe() } }
        .task { await session.closing.run { await guests.observe() } }
        .sheet(isPresented: $showsNewGroup) {
            NewGroupView(account: account, service: service) { selection = $0 }
        }
        .sheet(isPresented: $showsProfile) {
            ProfileView(account: account, pendingSetup: session.pendingSetup)
        }
        .errorAlert($list.error)
        .errorAlert($voice.error)
        .errorAlert($guests.error)
        .errorAlert($guestRoom.error)
        .alert("Kannu", isPresented: $voice.isPutOut) {
            Button("OK") {}
        } message: {
            Text("You are no longer in the group, so its voice room closed for you.")
        }
        .alert(
            "Kannu",
            isPresented: Binding(get: { guests.roomGone != nil }, set: { if !$0 { guests.roomGone = nil } }),
            presenting: guests.roomGone
        ) { _ in
            Button("OK") {}
        } message: { gone in
            Text(gone.text)
        }
        .environment(session.sharing)
        .environment(\.chats, list.chats)
        #if os(macOS)
        .dismissalConfirmationDialog("End the guest room?", shouldPresent: guests.leavingEndsRoom) {
            Button("End the room", role: .destructive) {}
        } message: {
            Text(
                "Kannu sees no other member of the group in the guest room you are in. Leaving ends it: its guests are put out and its link stops working."
            )
        }
        #endif
    }
}

/// Said in the chat list and in the open chat while no relay can be reached.
struct ConnectionLine: View {
    var body: some View {
        Label("No connection to a relay. Messages do not go out or come in.", systemImage: "wifi.slash")
            .font(.footnote)
            .foregroundStyle(.secondary)
    }
}

/// The room this device is in, at the foot of the chat list whichever chat is open: its chat's title,
/// which opens the chat, how the call is, and the room's controls. Where the list is out of sight, at
/// the foot of another chat.
struct RoomBar: View {
    let voice: VoiceRoomModel
    let guests: GuestRoomsModel
    let chats: [Chat]
    @Binding var selection: Chat.ID?

    /// Of the room the device is in.
    var groupID: Chat.ID? { voice.joinedGroupID ?? guests.joinedGroupID }

    var body: some View {
        if let groupID = voice.joinedGroupID {
            bar(
                groupID, kind: "Voice room", symbol: "waveform", connection: voice.connection,
                isSpeaking: voice.isSpeaking
            ) {
                VoiceRoomControls(voice: voice)
            }
        } else if let groupID = guests.joinedGroupID {
            bar(groupID, kind: "Guest room", symbol: "person.2.wave.2", connection: guests.room.connection) {
                GuestRoomControls(guests: guests)
            }
        }
    }

    private func bar(
        _ groupID: Chat.ID, kind: LocalizedStringKey, symbol: String, connection: RoomConnection,
        isSpeaking: Bool? = nil, @ViewBuilder controls: () -> some View
    ) -> some View {
        // The controls stand under the title: beside it, they leave it no room in a narrow sidebar.
        VStack(alignment: .leading, spacing: 6) {
            Button {
                selection = groupID
            } label: {
                VStack(alignment: .leading, spacing: 2) {
                    HStack {
                        Label {
                            chats.first { $0.id == groupID }?.title.text ?? Text(kind)
                        } icon: {
                            Image(systemName: symbol)
                        }
                        if let isSpeaking { SpeakingMark("You are speaking", isOn: isSpeaking) }
                    }
                    Text("\(Text(kind)): \(Text(connection.text))")
                        .font(.footnote)
                        .foregroundStyle(connection == .incomplete ? AnyShapeStyle(.red) : AnyShapeStyle(.secondary))
                }
                .lineLimit(1)
                .frame(maxWidth: .infinity, alignment: .leading)
                .contentShape(.rect)
            }
            .buttonStyle(.plain)
            controls()
            TalkingLine(choices: voice.choices)
        }
        .padding(.horizontal)
        .padding(.vertical, 8)
        .background(.bar)
    }
}

private struct ChatRow: View {
    let chat: Chat
    let voice: VoiceRoomModel

    var body: some View {
        VStack(alignment: .leading, spacing: 2) {
            HStack(alignment: .top) {
                VStack(alignment: .leading, spacing: 2) {
                    chat.title.text
                        .font(.headline)
                        .lineLimit(1)
                    if let line {
                        line
                            .font(.subheadline)
                            .foregroundStyle(.secondary)
                            .lineLimit(2)
                    }
                }
                Spacer()
                VStack(alignment: .trailing, spacing: 4) {
                    if let preview = chat.preview {
                        Text(preview.sentAt, format: .relative(presentation: .named))
                            .font(.caption)
                            .foregroundStyle(.secondary)
                    }
                    if chat.unreadCount > 0 {
                        Text(chat.unreadCount, format: .number)
                            .font(.caption.bold())
                            .padding(.horizontal, 6)
                            .padding(.vertical, 2)
                            .background(.tint, in: .capsule)
                            .foregroundStyle(.white)
                            .accessibilityLabel("\(chat.unreadCount) unread messages")
                    }
                }
            }
            RoomPeople(voice: voice, groupID: chat.id)
        }
    }

    private var line: Text? {
        if let draft = chat.draft { return Text("Draft: \(draft)") }
        return chat.preview.map(previewText)
    }

    private func previewText(_ preview: Chat.Preview) -> Text {
        guard case .text = preview.content else { return preview.content.text }
        if preview.isOwn { return Text("You: \(preview.content.text)") }
        if let name = preview.senderName { return Text("\(name): \(preview.content.text)") }
        return preview.content.text
    }
}

/// Who is in a chat's voice room, a line each, under the chat in the list. In the room this device is
/// in, with what each does there. A view of its own, so that a change of who speaks redraws it alone.
private struct RoomPeople: View {
    let voice: VoiceRoomModel
    let groupID: Chat.ID

    var body: some View {
        let isHere = voice.joinedGroupID == groupID
        let people = isHere ? voice.participants : voice.seen[groupID] ?? []
        if isHere || !people.isEmpty {
            let you = String(localized: "You")
            VStack(alignment: .leading, spacing: 1) {
                if isHere {
                    line(
                        you, isSpeaking: voice.isSpeaking, isMuted: voice.choices.isMicrophoneClosed,
                        isDeafened: voice.choices.isDeafened)
                }
                ForEach(people) { person in
                    line(
                        person.displayName, isSpeaking: person.isSpeaking, isMuted: person.mark == .muted,
                        isDeafened: person.mark == .deafened)
                }
            }
            .font(.footnote)
            .foregroundStyle(.secondary)
            .padding(.leading, 12)
            .accessibilityElement(children: .ignore)
            .accessibilityLabel(Text.inTheRoom(spoken(you: isHere ? you : nil, people)))
        }
    }

    /// Each person with what their line shows, for a screen reader.
    private func spoken(you: String?, _ people: [VoiceRoomModel.Participant]) -> [String] {
        func said(_ name: String, isSpeaking: Bool, isMuted: Bool, isDeafened: Bool) -> String {
            if isDeafened { return String(localized: "\(name) (deafened)") }
            if isMuted { return String(localized: "\(name) (muted)") }
            if isSpeaking { return String(localized: "\(name) (speaking)") }
            return name
        }
        let own = you.map {
            said(
                $0, isSpeaking: voice.isSpeaking, isMuted: voice.choices.isMicrophoneClosed,
                isDeafened: voice.choices.isDeafened)
        }
        return [own].compactMap { $0 }
            + people.map {
                said(
                    $0.displayName, isSpeaking: $0.isSpeaking, isMuted: $0.mark == .muted,
                    isDeafened: $0.mark == .deafened)
            }
    }

    private func line(_ name: String, isSpeaking: Bool, isMuted: Bool, isDeafened: Bool) -> some View {
        HStack {
            Text(verbatim: name).lineLimit(1)
            SpeakingMark("Speaking", isOn: isSpeaking)
            Spacer(minLength: 0)
            if isDeafened {
                Text("Deafened").fixedSize()
            } else if isMuted {
                Text("Muted").fixedSize()
            }
        }
    }
}

private struct InvitationRow: View {
    let invitation: Chat
    let list: ChatListModel

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            invitation.title.text.font(.headline)
            HStack {
                Button("Accept") {
                    Task { await list.accept(invitation) }
                }
                .buttonStyle(.borderedProminent)
                Button("Decline", role: .destructive) {
                    Task { await list.decline(invitation) }
                }
                .buttonStyle(.bordered)
                if list.answering == invitation.id { ProgressView().controlSize(.small) }
            }
            .disabled(list.answering != nil)
        }
        .padding(.vertical, 2)
    }
}
