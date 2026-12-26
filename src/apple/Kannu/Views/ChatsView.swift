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
    @State private var showsNewGroup = false
    @State private var showsProfile = false

    init(account: Account, service: any ChatService, session: SessionModel) {
        self.account = account
        self.service = service
        self.session = session
        _list = State(initialValue: ChatListModel(account: account, service: service))
        _connection = State(initialValue: ConnectionModel(service: service))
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
        NavigationSplitView {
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
                        ChatRow(chat: chat).tag(chat.id)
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
            .safeAreaInset(edge: .bottom) {
                if let groupID = voice.joinedGroupID {
                    VStack(alignment: .leading, spacing: 4) {
                        HStack {
                            Button {
                                selection = groupID
                            } label: {
                                Label {
                                    list.chats.first { $0.id == groupID }?.title.text ?? Text("Voice room")
                                } icon: {
                                    Image(systemName: "waveform")
                                }
                                .lineLimit(1)
                            }
                            .buttonStyle(.plain)
                            Spacer()
                            VoiceRoomControls(voice: voice)
                        }
                        TalkingLine(choices: session.choices)
                    }
                    .padding(.horizontal)
                    .padding(.vertical, 8)
                    .background(.bar)
                } else if let groupID = guests.joinedGroupID {
                    VStack(alignment: .leading, spacing: 4) {
                        HStack {
                            Button {
                                selection = groupID
                            } label: {
                                Label {
                                    list.chats.first { $0.id == groupID }?.title.text ?? Text("Guest room")
                                } icon: {
                                    Image(systemName: "person.2.wave.2")
                                }
                                .lineLimit(1)
                            }
                            .buttonStyle(.plain)
                            Spacer()
                            GuestRoomControls(guests: guests)
                        }
                        TalkingLine(choices: session.choices)
                    }
                    .padding(.horizontal)
                    .padding(.vertical, 8)
                    .background(.bar)
                }
            }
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
                    connection: connection, closing: session.closing)
                    .id(selection)
            } else {
                ContentUnavailableView("Pick a chat", systemImage: "bubble.left")
            }
        }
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

private struct ChatRow: View {
    let chat: Chat

    var body: some View {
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
