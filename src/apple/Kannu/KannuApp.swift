import KannuCore
import SwiftUI

@main
struct KannuApp: App {
    @State private var session = KannuApp.session
    /// Also of an app that the system started for a share, which has no window.
    private static let session = SessionModel(
        guestRelays: KannuConfiguration.guestRelays(testRelay: KannuApp.testRelay), choices: KannuApp.choices,
        makeShares: { account, service in
            try await LocationShares(
                account: account, service: service,
                transport: RelayPositionTransport(
                    relays: KannuConfiguration.positionRelays(testRelay: KannuApp.testRelay)),
                store: KeychainLocationShareStore(
                    keychainService: KannuConfiguration.keychainService(testRelay: KannuApp.testRelay)))
        }, phone: KannuApp.phone
    ) {
        try KannuClient(configuration: .standard(testRelay: KannuApp.testRelay))
    }
    @Environment(\.scenePhase) private var scenePhase
    #if os(macOS)
    @NSApplicationDelegateAdaptor private var quitting: Quitting
    private static let phone: (any PhoneLocation)? = nil
    #else
    @UIApplicationDelegateAdaptor private var waking: Waking
    fileprivate static let phone = SystemPhoneLocation()
    #endif

    var body: some Scene {
        #if os(macOS)
        // One window: a second one would have rooms and a microphone of its own.
        Window("Kannu", id: "main") {
            root.onAppear { quitting.closing = session.closing }
        }
        .defaultSize(width: 900, height: 600)
        .commands { CallCommands(choices: session.choices) }
        #else
        WindowGroup { root }
            .backgroundTask(.appRefresh(SystemPhoneLocation.refreshTask)) { await KannuApp.session.backgroundRefresh() }
        #endif
    }

    #if os(iOS)
    fileprivate static func wake() async {
        await session.load()
        await session.resumeShares()
    }
    #endif

    private var root: some View {
        RootView(session: session)
            .onChange(of: scenePhase) { _, phase in
                if phase == .active { Task { await session.becameActive() } }
                if phase == .background { Task { await session.wentToBack() } }
            }
    }

    /// On a test relay the app has other accounts, so it leaves the choices of the normal ones alone.
    private static var choices: CallChoicesModel {
        let store = testRelay == nil ? UserDefaults.standard : nil
        #if os(macOS)
        return CallChoicesModel(store: store, keys: SystemTalkKeySource(), devices: SystemAudioDevices())
        #else
        return CallChoicesModel(store: store)
        #endif
    }

    /// Read from the launch arguments alone, so no stored setting leaves the app on a test relay.
    nonisolated private static var testRelay: String? {
        #if DEBUG
        UserDefaults.standard.volatileDomain(forName: UserDefaults.argumentDomain)[
            KannuConfiguration.testRelayArgument] as? String
        #else
        nil
        #endif
    }
}

#if os(macOS)
/// Mutes and deafens from the keyboard, also under an open sheet or popover.
private struct CallCommands: Commands {
    let choices: CallChoicesModel

    var body: some Commands {
        CommandMenu("Call") {
            Group {
                Button(choices.isMicrophoneClosed ? "Unmute" : "Mute") { once(choices.switchMute) }
                    .keyboardShortcut("m", modifiers: [.command, .shift])
                Button(choices.isDeafened ? "Undeafen" : "Deafen") { once(choices.switchDeafen) }
                    .keyboardShortcut("d", modifiers: [.command, .shift])
            }
            .disabled(!choices.canSwitch)
        }
    }

    /// macOS chooses the entry again and again while its keys are held.
    private func once(_ act: () -> Void) {
        if let event = NSApp.currentEvent, event.type == .keyDown, event.isARepeat { return }
        act()
    }
}

/// Holds the quit back until a room is left and a draft stored. A close of the app's only window
/// quits it too.
private final class Quitting: NSObject, NSApplicationDelegate {
    var closing: ClosingWork?
    private var isFinished = false

    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        guard let closing, !closing.isIdle, !isFinished else { return .terminateNow }
        var isWorking = false
        var isHeld = true
        Task {
            isWorking = true
            await closing.finish(within: .seconds(5))
            isFinished = true
            guard isHeld else { return RunLoop.main.perform { MainActor.assumeIsolated { sender.terminate(nil) } } }
            sender.reply(toApplicationShouldTerminate: true)
        }
        // A quit asked for from the main queue holds that queue while it waits, and the work runs
        // on it: the quit is taken back then, and asked for again once the work is done.
        let look = Timer(timeInterval: 0.5, repeats: false) { _ in
            MainActor.assumeIsolated {
                guard !isWorking else { return }
                isHeld = false
                sender.reply(toApplicationShouldTerminate: false)
            }
        }
        RunLoop.main.add(look, forMode: .modalPanel)
        return .terminateLater
    }
}
#else
/// Opens the account when the system starts Kannu for a share, where no view does.
private final class Waking: NSObject, UIApplicationDelegate {
    func application(
        _ application: UIApplication, didFinishLaunchingWithOptions options: [UIApplication.LaunchOptionsKey: Any]? = nil
    ) -> Bool {
        if KannuApp.phone.isSharing {
            Task { await KannuApp.phone.awake { await KannuApp.wake() } }
        }
        return true
    }
}
#endif
