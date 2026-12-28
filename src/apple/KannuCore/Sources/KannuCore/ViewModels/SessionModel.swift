import Foundation
import Observation

/// What the app shows first: nothing yet, the welcome screen, the checks on an existing key,
/// or the chats of the account on this device.
@MainActor
@Observable
public final class SessionModel {
    public enum Phase {
        case loading
        /// The storage could not be opened.
        case unavailable(KannuError)
        case welcome
        case signingIn(SignInModel)
        case ready(Account)
    }

    public private(set) var phase: Phase = .loading
    /// Nil once the account's relay lists and KeyPackage are published.
    public private(set) var pendingSetup: AccountSetupState?
    public private(set) var isWorking = false
    public var error: KannuError?
    public private(set) var service: (any ChatService)?
    /// The account's shares of the live map. Nil until what the device keeps of them was read.
    public private(set) var shares: LocationShares?
    /// What the person starts, sees and stops of them. Nil until `shares` was read.
    public private(set) var sharing: LocationSharingModel?
    /// The relays guest rooms signal through.
    public let guestRelays: [String]
    /// What the person chose for the sound of their calls.
    public let choices: CallChoicesModel
    /// What the app sees to its end before it quits.
    public let closing = ClosingWork()

    public typealias MakeShares = @Sendable (Account, any ChatService) async throws -> LocationShares

    @ObservationIgnored private let makeService: @Sendable () async throws -> any ChatService
    @ObservationIgnored private let makeShares: MakeShares?
    @ObservationIgnored private var openingShares: Task<LocationShares?, Never>?
    @ObservationIgnored private let phone: (any PhoneLocation)?
    @ObservationIgnored private var loading: Task<Void, Never>?
    @ObservationIgnored private var isInFront = false
    @ObservationIgnored private var setupWatch: Task<Void, Never>?
    @ObservationIgnored private let setupPollInterval: Duration

    /// A computer gives no `phone` and shares nothing.
    public init(
        setupPollInterval: Duration = .seconds(1),
        guestRelays: [String] = KannuConfiguration.defaultGuestRelays,
        choices: CallChoicesModel = CallChoicesModel(),
        makeShares: MakeShares? = nil,
        phone: (any PhoneLocation)? = nil,
        makeService: @escaping @Sendable () async throws -> any ChatService
    ) {
        self.setupPollInterval = setupPollInterval
        self.guestRelays = guestRelays
        self.choices = choices
        self.makeShares = makeShares
        self.phone = phone
        self.makeService = makeService
    }

    /// Loads once, also when the first window and a wake by the system ask for it together.
    public func load() async {
        let loading = loading ?? Task { await loadNow() }
        self.loading = loading
        await loading.value
        if self.loading == loading { self.loading = nil }
    }

    private func loadNow() async {
        guard service == nil else { return }
        do {
            let service = try await makeService()
            try await service.start()
            self.service = service
            try await showFirstAccount()
        } catch {
            phase = .unavailable(Self.kannuError(error))
        }
    }

    public func createAccount() async {
        await work { service in
            let account = try await service.createAccount()
            self.enter(account)
        }
    }

    public func signIn(secretKey: String) async {
        await work { service in
            let progress = try await service.beginSignIn(secretKey: secretKey)
            self.showSignIn(progress, service: service)
        }
    }

    public func becameActive() async {
        isInFront = true
        // The system may have started the app while the storage was still locked.
        if case .unavailable = phase { await load() }
        await service?.connectivityRestored()
        await resumeShares()
        await sharing?.cameToFront()
    }

    public func wentToBack() async {
        isInFront = false
        await sharing?.wentToBack()
    }

    /// For the background refresh that the phone asked the system for.
    public func backgroundRefresh() async {
        await load()
        await resumeShares()
        await sharing?.backgroundRefresh()
    }

    /// Goes on with what is left of the account's shares, now that a relay may answer.
    public func resumeShares() async {
        await openShares()?.resume()
    }

    /// For the chat list to call before it accepts a group's invitation, which goes on whatever
    /// comes of this.
    public func endShares(beforeAccepting groupID: String) async {
        await openShares()?.endBeforeAccepting(groupID)
    }

    /// Reads them again at the next call when the keychain gave no answer.
    private func openShares() async -> LocationShares? {
        if let shares { return shares }
        guard let makeShares, let service, case .ready(let account) = phase else { return nil }
        let opening = openingShares ?? Task {
            do {
                return try await makeShares(account, service)
            } catch {
                CallLog.note("the location shares could not be opened: \(Self.kannuError(error))")
                return nil
            }
        }
        openingShares = opening
        let opened = await opening.value
        if openingShares == opening {
            openingShares = nil
            shares = opened
            if let opened {
                let sharing = LocationSharingModel(shares: opened, phone: phone)
                self.sharing = sharing
                if isInFront { Task { await sharing.cameToFront() } }
            }
        }
        return opened
    }

    private func showFirstAccount() async throws {
        guard let service else { return }
        guard let account = try await service.accounts().first else {
            // What an account that is gone had chosen names people it talked with.
            choices.forget()
            phase = .welcome
            return
        }
        if let progress = try await service.pendingSignIn(accountID: account.id) {
            showSignIn(progress, service: service)
        } else {
            enter(account)
        }
    }

    private func showSignIn(_ progress: SignInProgress, service: any ChatService) {
        let model = SignInModel(progress: progress, service: service)
        model.onFinished = { [weak self] in
            Task { await self?.signInEnded() }
        }
        phase = .signingIn(model)
    }

    private func signInEnded() async {
        do {
            try await showFirstAccount()
        } catch {
            self.error = Self.kannuError(error)
            phase = .welcome
        }
    }

    private func enter(_ account: Account) {
        phase = .ready(account)
        CallLog.note("signed in as \(account.npub)")
        setupWatch?.cancel()
        setupWatch = Task { [weak self] in await self?.watchSetup(of: account) }
        Task { await resumeShares() }
    }

    private func watchSetup(of account: Account) async {
        while !Task.isCancelled, let service {
            guard let state = try? await service.setupState(of: account) else { return }
            CallLog.note("account setup is \(state)")
            pendingSetup = state == .networkReady ? nil : state
            if state == .networkReady || state == .recoveryRequired { return }
            try? await Task.sleep(for: setupPollInterval)
        }
    }

    private func work(_ body: (any ChatService) async throws -> Void) async {
        guard let service, !isWorking else { return }
        isWorking = true
        defer { isWorking = false }
        do {
            try await body(service)
        } catch {
            self.error = Self.kannuError(error)
        }
    }

    static func kannuError(_ error: Error) -> KannuError {
        (error as? KannuError) ?? .other(String(describing: error))
    }
}
