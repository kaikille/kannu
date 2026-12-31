import KannuCore
import SwiftUI

struct ConversationView: View {
    let service: any ChatService
    let voice: VoiceRoomModel
    let guests: GuestRoomsModel
    let connection: ConnectionModel
    let closing: ClosingWork
    /// The room the device is in, where the list that shows it is out of sight.
    let roomBar: RoomBar?
    @State private var model: ConversationModel
    @State private var showsInvite = false
    @Environment(\.scenePhase) private var scenePhase

    init(
        account: Account, groupID: String, service: any ChatService, voice: VoiceRoomModel, guests: GuestRoomsModel,
        connection: ConnectionModel, closing: ClosingWork, roomBar: RoomBar? = nil
    ) {
        self.service = service
        self.voice = voice
        self.guests = guests
        self.connection = connection
        self.closing = closing
        self.roomBar = roomBar
        _model = State(initialValue: ConversationModel(account: account, groupID: groupID, service: service))
    }

    var body: some View {
        @Bindable var model = model
        MessageList(model: model)
        .overlay {
            if model.conversation == nil { ProgressView() }
        }
        .safeAreaInset(edge: .top) {
            VStack(spacing: 0) {
                if connection.isLost {
                    ConnectionLine()
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .padding(.horizontal)
                        .padding(.vertical, 6)
                        .background(.bar)
                }
                if model.conversation?.isInvitation == false {
                    VoiceRoomBar(voice: voice, guests: guests, groupID: model.groupID, canJoin: model.canJoinRoom)
                    if voice.joinedGroupID == model.groupID, let peer = voice.shownScreen {
                        SharedScreen(voice: voice, peer: peer)
                    }
                    if KannuConfiguration.showsGuestRooms {
                        Divider()
                        GuestRoomBar(guests: guests, voice: voice, groupID: model.groupID, canJoin: model.canJoinRoom)
                    }
                }
            }
        }
        .safeAreaInset(edge: .bottom) {
            VStack(spacing: 0) {
                // This chat's own room has its bar above.
                if let roomBar, roomBar.groupID != model.groupID { roomBar }
                composer
            }
        }
        .modifier(LiveMapButton(conversation: model, service: service))
        .navigationTitle(model.conversation?.title.text ?? Text(verbatim: ""))
        #if os(iOS)
        .navigationBarTitleDisplayMode(.inline)
        #endif
        .toolbar {
            ToolbarItem(placement: .primaryAction) {
                Button("Invite", systemImage: "person.badge.plus") { showsInvite = true }
                    .disabled(model.conversation?.canInvite != true)
            }
        }
        .task { await closing.run { await model.observe() } }
        .task(id: model.draft) { await model.draftChanged() }
        .onChange(of: scenePhase) { _, phase in
            guard phase != .active else { return }
            Task { await model.saveDraft() }
        }
        .sheet(isPresented: $showsInvite) {
            InviteView(account: model.account, groupID: model.groupID, service: service)
        }
        .errorAlert($model.error)
    }

    private var composer: some View {
        @Bindable var model = model
        return HStack(alignment: .bottom) {
            TextField("Message", text: $model.draft, axis: .vertical)
                .textFieldStyle(.roundedBorder)
                .lineLimit(1...6)
                .onSubmit(send)
            Button("Send", systemImage: "arrow.up.circle.fill", action: send)
                .labelStyle(.iconOnly)
                .font(.title2)
                .disabled(!model.canSend)
                .keyboardShortcut(.return, modifiers: .command)
        }
        .padding(.horizontal)
        .padding(.vertical, 8)
        .background(.bar)
    }

    private func send() {
        Task { await model.send() }
    }
}

private struct MessageList: View {
    let model: ConversationModel
    @State private var position = ScrollPosition(idType: ChatMessage.ID.self, edge: .bottom)
    @State private var place = ChatPlace()
    /// The first message shown while the view moves. Older ones wait until it rests, since a view
    /// that is being scrolled jumps to them.
    @State private var first: ChatMessage.ID?
    @State private var shown: Set<ChatMessage.ID> = []
    #if os(macOS)
    @State private var isUncovered = NSApp.occlusionState.contains(.visible)
    #else
    private let isUncovered = true
    #endif
    @Environment(\.calendar) private var calendar
    @Environment(\.scenePhase) private var scenePhase
    @Environment(\.appearsActive) private var appearsActive

    var body: some View {
        let conversation = model.conversation?.starting(at: first)
        let messages = conversation?.messages ?? []
        let dayStarts = conversation?.dayStarts(in: calendar) ?? []
        ScrollView {
            LazyVStack(spacing: 8) {
                ForEach(messages) { message in
                    VStack(spacing: 8) {
                        if dayStarts.contains(message.id) {
                            Text(message.sentAt, format: .dateTime.weekday(.wide).day().month(.wide).year())
                                .font(.footnote.bold())
                                .foregroundStyle(.secondary)
                                .padding(.top, 8)
                                .accessibilityAddTraits(.isHeader)
                        }
                        MessageRow(message: message, model: model)
                    }
                    .onAppear {
                        if message.id == messages.first?.id { model.loadOlder() }
                    }
                    // The least part of a message counts, since half of a long one may never fit.
                    .onScrollVisibilityChange(threshold: 0.001) { isShown in
                        if isShown { shown.insert(message.id) } else { shown.remove(message.id) }
                    }
                    .onDisappear { shown.remove(message.id) }
                }
            }
            .scrollTargetLayout()
        }
        // A padding of the stack would be left out when a new message is scrolled to.
        .contentMargins(16, for: .scrollContent)
        .defaultScrollAnchor(.bottom)
        .scrollPosition($position, anchor: .bottom)
        .onScrollPhaseChange { _, phase in
            first = phase == .idle ? nil : first ?? messages.first?.id
        }
        .onScrollGeometryChange(for: ScrollGeometry.self) { $0 } action: { old, new in
            place.viewMoved(
                from: old.visibleRect.maxY, to: new.visibleRect.maxY,
                end: new.contentSize.height + new.contentInsets.bottom)
        }
        .onChange(of: messages.last?.id) {
            if place.isAtEnd { position.scrollTo(edge: .bottom) }
        }
        #if os(macOS)
        .onReceive(NotificationCenter.default.publisher(for: NSApplication.didChangeOcclusionStateNotification)) { _ in
            isUncovered = NSApp.occlusionState.contains(.visible)
        }
        #endif
        .onChange(of: look) { _, look in
            guard look.isSeen else { return }
            Task { await model.looked(at: look.shown, isAtEnd: look.showsEnd) }
        }
    }

    /// On the Mac the scene can be active while another app is in front, which only the window
    /// tells, and the window can appear active while no part of it can be seen.
    private var look: Look {
        Look(
            isSeen: scenePhase == .active && appearsActive && isUncovered, shown: shown, showsEnd: place.showsEnd,
            counted: model.conversation?.counted)
    }

    private struct Look: Equatable {
        var isSeen: Bool
        var shown: Set<ChatMessage.ID>
        var showsEnd: Bool
        var counted: [ChatMessage.ID]?
    }
}

private struct MessageRow: View {
    let message: ChatMessage
    let model: ConversationModel

    var body: some View {
        if case .system = message.content {
            message.content.text
                .font(.footnote)
                .foregroundStyle(.secondary)
                .frame(maxWidth: .infinity)
        } else {
            HStack {
                if message.isOwn { Spacer(minLength: 40) }
                VStack(alignment: message.isOwn ? .trailing : .leading, spacing: 2) {
                    if !message.isOwn {
                        Text(verbatim: message.senderName)
                            .font(.caption)
                            .foregroundStyle(.secondary)
                    }
                    text
                        .textSelection(.enabled)
                        .padding(.horizontal, 12)
                        .padding(.vertical, 8)
                        .background(
                            message.isOwn ? AnyShapeStyle(.tint.opacity(0.25)) : AnyShapeStyle(.quaternary),
                            in: .rect(cornerRadius: 14))
                    HStack(spacing: 4) {
                        Text(message.sentAt, format: .dateTime.hour().minute())
                        delivery
                    }
                    .font(.caption2)
                    .foregroundStyle(.secondary)
                }
                if !message.isOwn { Spacer(minLength: 40) }
            }
        }
    }

    private var text: Text {
        guard case .text(let text) = message.content else { return message.content.text }
        var shown = AttributedString(messageText: text)
        for run in shown.runs where run.link != nil { shown[run.range].underlineStyle = .single }
        return Text(shown)
    }

    @ViewBuilder private var delivery: some View {
        switch message.delivery {
        case .pending: Image(systemName: "clock").accessibilityLabel("Sending")
        case .sent: Image(systemName: "checkmark").accessibilityLabel("Sent")
        case .failed, .lost: notSent
        case nil: EmptyView()
        }
    }

    private var notSent: some View {
        Menu {
            Button("Send again", systemImage: "arrow.clockwise") {
                Task { await model.sendAgain(message) }
            }
            .disabled(!model.canSendAgain(message))
            if case .text(let text) = message.content {
                Button("Copy", systemImage: "doc.on.doc") { Clipboard.copy(text) }
            }
            if message.delivery == .failed {
                Button("Delete", systemImage: "trash", role: .destructive) {
                    Task { await model.delete(message) }
                }
            }
        } label: {
            Label("Not sent", systemImage: "exclamationmark.circle")
                .foregroundStyle(.red)
                #if os(iOS)
                .frame(minWidth: 44, minHeight: 44)
                #endif
                .contentShape(.rect)
        }
        .menuStyle(.button)
        .buttonStyle(.plain)
        .fixedSize()
    }
}
