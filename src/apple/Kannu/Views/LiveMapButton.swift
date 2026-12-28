import KannuCore
import SwiftUI

/// The map's button in a chat's header, which says how many share there, and the map it opens: over
/// the screen on an iPhone, and on the Mac beside the chat, or in its place where there is no room
/// for both.
struct LiveMapButton: ViewModifier {
    let conversation: ConversationModel
    let service: any ChatService
    @Environment(LocationSharingModel.self) private var sharing: LocationSharingModel?
    @State private var showsMap = false
    #if os(macOS)
    @State private var width = 0.0

    /// The least of a chat beside its map, and the least and the usual of the map.
    private static let chatWidth = 280.0
    private static let leastWidth = 240.0
    private static let usualWidth = 360.0
    #endif

    private var isMember: Bool { conversation.conversation?.isInvitation == false }

    func body(content: Content) -> some View {
        withMap(content)
            .toolbar {
                if let sharing {
                    ToolbarItem(placement: Self.placement) { button(sharing.counts[conversation.groupID] ?? 0) }
                }
            }
            .task(id: isMember && sharing != nil) {
                if isMember { await sharing?.follow(conversation.groupID) }
            }
    }

    private func button(_ count: Int) -> some View {
        Button {
            showsMap.toggle()
        } label: {
            HStack(spacing: 4) {
                Image(systemName: count > 0 ? "map.fill" : "map")
                if count > 0 { Text(count, format: .number) }
            }
        }
        .disabled(!isMember)
        #if os(macOS)
        .help(showsMap ? "Close the map" : "Map")
        #endif
        .accessibilityLabel(count > 0 ? Text("Map, \(count) sharing their location") : Text("Map"))
    }

    #if os(iOS)
    private static let placement = ToolbarItemPlacement.topBarTrailing

    private func withMap(_ chat: Content) -> some View {
        chat.fullScreenCover(isPresented: $showsMap) {
            if let sharing {
                LiveMapView(
                    account: conversation.account, groupID: conversation.groupID, service: service, sharing: sharing,
                    canShare: conversation.canJoinRoom)
            }
        }
    }
    #else
    private static let placement = ToolbarItemPlacement.primaryAction

    private func withMap(_ chat: Content) -> some View {
        let isAlone = showsMap && width < Self.chatWidth + Self.leastWidth
        return HStack(spacing: 0) {
            // Away, not covered: what nobody sees is not read.
            if !isAlone { chat.frame(maxWidth: .infinity) }
            if showsMap, let sharing {
                if !isAlone { Divider() }
                LiveMapPanel(
                    account: conversation.account, groupID: conversation.groupID, service: service, sharing: sharing,
                    hasBack: isAlone, close: { showsMap = false }
                )
                .frame(width: isAlone ? nil : min(max(Self.usualWidth, width * 0.4), width - Self.chatWidth))
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .onGeometryChange(for: Double.self) { $0.size.width } action: { width = $0 }
    }
    #endif
}
