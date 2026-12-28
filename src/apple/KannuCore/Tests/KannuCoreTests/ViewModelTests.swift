import Foundation
import Testing

@testable import KannuCore

@MainActor
@Suite struct SessionModelTests {
    private func session(_ service: FakeChatService) -> SessionModel {
        SessionModel(setupPollInterval: .milliseconds(5)) { service }
    }

    @Test func aDeviceWithNoAccountShowsTheWelcomeScreen() async {
        let model = session(FakeChatService())
        await model.load()
        guard case .welcome = model.phase else {
            Issue.record("expected welcome")
            return
        }
    }

    @Test func aStorageRootAnotherProcessHoldsIsReported() async {
        let model = SessionModel { throw KannuError.storageBusy }
        await model.load()
        guard case .unavailable(.storageBusy) = model.phase else {
            Issue.record("expected unavailable")
            return
        }
    }

    @Test func creatingAnAccountEntersTheChatsAndWatchesPublication() async {
        let service = FakeChatService()
        await service.set(setupStates: [.localReady, .publishing, .networkReady])
        let model = session(service)
        await model.load()
        await model.createAccount()
        guard case .ready(let account) = model.phase else {
            Issue.record("expected ready")
            return
        }
        #expect(account.id == "created")
        #expect(await eventually { model.pendingSetup == .publishing })
        #expect(await eventually { model.pendingSetup == nil })
    }

    @Test func anExistingAccountOpensWithoutTheWelcomeScreen() async {
        let service = FakeChatService()
        await service.set(accounts: [.test("alice")])
        let model = session(service)
        await model.load()
        guard case .ready(let account) = model.phase else {
            Issue.record("expected ready")
            return
        }
        #expect(account.id == "alice")
    }

    @Test func anUnfinishedSignInResumesAfterARestart() async {
        let service = FakeChatService()
        await service.set(accounts: [.test("imported")])
        await service.set(pending: .test())
        let model = session(service)
        await model.load()
        guard case .signingIn = model.phase else {
            Issue.record("expected signing in")
            return
        }
    }

    @Test func aBadSecretKeyStaysOnTheWelcomeScreenWithAnError() async {
        let model = session(FakeChatService())
        await model.load()
        await model.signIn(secretKey: "npub1abc")
        #expect(model.error == .invalidSecretKey)
        guard case .welcome = model.phase else {
            Issue.record("expected welcome")
            return
        }
    }

    @Test func aFinishedSignInEntersTheChats() async {
        let service = FakeChatService()
        await service.set(signInResults: [.test(revision: 1), .test(revision: 2, ready: true)])
        let model = session(service)
        await model.load()
        await model.signIn(secretKey: "nsec1abc")
        guard case .signingIn(let signIn) = model.phase else {
            Issue.record("expected signing in")
            return
        }
        await service.set(accounts: [.test("imported")])
        let run = Task { await signIn.run() }
        let entered = await eventually {
            if case .ready = model.phase { true } else { false }
        }
        run.cancel()
        #expect(entered)
    }

    // MARK: The live map's shares

    /// Alice's phone, whose app closed before it could tell the group of a share's end, and which
    /// still cannot until its group can be read.
    private func phoneThatOwesAnEnd() async throws -> MapDevice {
        let phone = try await MapDevice(MapWorld(), "alice")
        try await phone.shares.start(in: "group")
        await phone.service.set(rosterFailure: .other("no"), ofGroup: "group")
        await phone.shares.endBeforeAccepting("group")
        try await phone.restart()
        #expect(phone.kept.count == 1)
        await phone.service.set(accounts: [.test("alice")])
        return phone
    }

    private func isEndTold(_ phone: MapDevice) async -> Bool {
        let sent = await phone.sent
        return sent.count == 2 && sent[1] == .off(sent[0].share)
    }

    private func session(
        _ device: MapDevice, phone: FakePhoneLocation? = nil, opens: @escaping @Sendable () throws -> Void = {}
    ) -> SessionModel {
        let shares = device.shares
        return SessionModel(
            makeShares: { account, _ in
                #expect(account.id == "alice")
                try opens()
                return shares
            }, phone: phone
        ) { device.service }
    }

    @Test func theStartGoesOnWithWhatIsLeftOfTheShares() async throws {
        let phone = try await phoneThatOwesAnEnd()
        await phone.service.set(rosterFailure: nil, ofGroup: "group")
        let model = session(phone)
        #expect(model.shares == nil)
        await model.load()
        #expect(await eventually { await isEndTold(phone) })
        #expect(model.shares === phone.shares)
    }

    @Test func aReturnToTheAppOrOfTheNetworkGoesOnWithThemToo() async throws {
        for returns in [SessionModel.becameActive, SessionModel.resumeShares] {
            let phone = try await phoneThatOwesAnEnd()
            let model = session(phone)
            await model.load()
            #expect(await eventually { model.shares != nil })
            await settle()
            #expect(await phone.sent.count == 1)
            await phone.service.set(rosterFailure: nil, ofGroup: "group")
            await returns(model)()
            #expect(await isEndTold(phone))
        }
    }

    @Test func aKeychainThatWasLockedAtTheStartIsReadLater() async throws {
        let phone = try await phoneThatOwesAnEnd()
        let tries = Locked(0)
        let model = session(phone) {
            tries.change { $0 += 1 }
            if tries.value == 1 { throw KannuError.other("locked") }
        }
        await model.load()
        #expect(await eventually { tries.value == 1 })
        await settle()
        #expect(model.shares == nil)
        #expect(model.error == nil)
        await model.becameActive()
        #expect(model.shares === phone.shares)
        await model.resumeShares()
        #expect(tries.value == 2)
    }

    @Test func aPhoneFollowsItsLocationForAShareAndAComputerHasNone() async throws {
        let device = try await MapDevice(MapWorld(), "alice")
        await device.service.set(accounts: [.test("alice")])
        let computer = session(device)
        await computer.load()
        #expect(await eventually { computer.sharing != nil })
        #expect(computer.sharing?.sender.access.isAllowed == false)

        let phone = FakePhoneLocation()
        let model = session(device, phone: phone)
        // The screen may come before the shares are open.
        await model.becameActive()
        await model.load()
        #expect(await eventually { model.sharing != nil })
        try await device.shares.start(in: "group")
        #expect(await eventually { phone.isFollowing })
        await model.wentToBack()
        #expect(!phone.isFollowing)
    }

    @Test func aWakeInTheBackgroundOpensTheSharesAndSends() async throws {
        let device = try await MapDevice(MapWorld(), "alice")
        await device.service.set(accounts: [.test("alice")])
        try await device.shares.start(in: "group")
        let phone = FakePhoneLocation()
        phone.place = device.here()
        let model = session(device, phone: phone)
        await model.backgroundRefresh()
        #expect(model.sharing != nil)
        #expect(await device.world.relay.events.count == 1)
        #expect(!phone.isFollowing)
    }

    @Test func aWindowAndAWakeStartTheServiceOnce() async {
        let made = Locked(0)
        let model = SessionModel {
            made.change { $0 += 1 }
            try await Task.sleep(for: .milliseconds(20))
            return FakeChatService()
        }
        async let first: Void = model.load()
        async let second: Void = model.load()
        _ = await (first, second)
        #expect(made.value == 1)
    }

    @Test func aStorageThatWasLockedAtTheStartIsOpenedOnTheScreen() async {
        let made = Locked(0)
        let model = SessionModel {
            if made.change({ $0 += 1; return $0 }) == 1 { throw KannuError.other("locked") }
            return FakeChatService()
        }
        await model.load()
        guard case .unavailable = model.phase else {
            Issue.record("opened a locked storage")
            return
        }
        await model.becameActive()
        #expect(model.service != nil)
        #expect(made.value == 2)
    }

    @Test func aDeviceWithNoAccountOpensNoShares() async {
        let model = SessionModel(
            makeShares: { _, _ in
                Issue.record("opened shares")
                throw KannuError.notReady
            }
        ) { FakeChatService() }
        await model.load()
        await model.becameActive()
        #expect(model.shares == nil)
    }

    @Test func anAcceptedInvitationEndsAShareFromBeforeIt() async throws {
        let phone = try await MapDevice(MapWorld(), "alice")
        await phone.service.set(accounts: [.test("alice")])
        try await phone.shares.start(in: "group")
        let model = session(phone)
        await model.load()
        let accepted = Locked<[Bool]>([])
        // The end may have been told already, and then nothing of the share is kept.
        let list = ChatListModel(account: .test("alice"), service: phone.service) { groupID in
            await model.endShares(beforeAccepting: groupID)
            let hasEnded = phone.kept.allSatisfy(\.hasEnded)
            let isAccepted = await !phone.service.accepted.isEmpty
            accepted.change { $0 += [hasEnded, isAccepted] }
        }
        await list.accept(.test("group", invitation: true))
        // Written down as ended, and before MarmotKit knew.
        #expect(accepted.value == [true, false])
        #expect(await phone.service.accepted == ["group"])
        #expect(await phone.shares.own().isEmpty)
    }
}

@MainActor
@Suite struct SignInModelTests {
    private let noticeStep = SignInProgress.Step(
        kind: .deviceNotice, status: .needsInput, actions: [.continueAnyway], problems: [])

    @Test func theChecksStopAtTheDeviceNoticeAndGoOnAfterTheAnswer() async {
        let service = FakeChatService()
        await service.set(signInResults: [
            .test(revision: 2, steps: [noticeStep]),
            .test(revision: 3),
            .test(revision: 4, ready: true),
        ])
        let model = SignInModel(progress: .test(revision: 1), service: service)
        var finished = false
        model.onFinished = { finished = true }
        let run = Task { await model.run() }
        #expect(await eventually { model.progress.revision == 2 && !model.isWorking })
        #expect(model.progress.needsUser)
        #expect(!finished)
        await model.perform(.acknowledgeDeviceNotice)
        run.cancel()
        #expect(await service.commands == [.acknowledgeDeviceNotice])
        #expect(model.progress.isReady)
        #expect(finished)
    }

    @Test func anOlderUpdateDoesNotReplaceANewerOne() async {
        let service = FakeChatService()
        await service.set(signInResults: [.test(revision: 5, steps: [noticeStep])])
        let model = SignInModel(progress: .test(revision: 1), service: service)
        let run = Task { await model.run() }
        #expect(await eventually { model.progress.revision == 5 })
        await service.push(signIn: .test(revision: 3))
        await service.push(signIn: .test(revision: 6, steps: [noticeStep]))
        #expect(await eventually { model.progress.revision == 6 })
        run.cancel()
    }

    @Test func cancellingRemovesTheAccountAndEndsTheSignIn() async {
        let service = FakeChatService()
        let model = SignInModel(progress: .test(), service: service)
        var finished = false
        model.onFinished = { finished = true }
        await model.cancel()
        #expect(await service.cancelledSignIns == ["imported"])
        #expect(finished)
    }
}

@MainActor
@Suite struct ChatListModelTests {
    @Test func invitationsAreKeptApartFromChats() async {
        let service = FakeChatService()
        let model = ChatListModel(account: .test("me"), service: service, retryInterval: .milliseconds(5))
        let observing = Task { await model.observe() }
        #expect(await eventually { await service.openChatFeeds == 1 })
        await service.push(chats: [.test("a"), .test("b", invitation: true), .test("c")])
        #expect(await eventually { model.isLoaded })
        #expect(model.chats.map(\.id) == ["a", "c"])
        #expect(model.invitations.map(\.id) == ["b"])
        observing.cancel()
    }

    @Test func aListMarmotKitIsStillPreparingIsTriedAgain() async {
        let service = FakeChatService()
        await service.set(notReadyCount: 2)
        let model = ChatListModel(account: .test("me"), service: service, retryInterval: .milliseconds(5))
        let observing = Task { await model.observe() }
        #expect(await eventually { await service.openChatFeeds == 1 })
        #expect(model.error == nil)
        observing.cancel()
    }

    @Test func aListMarmotKitClosedIsOpenedAgain() async {
        let service = FakeChatService()
        let model = ChatListModel(account: .test("me"), service: service, retryInterval: .milliseconds(5))
        let observing = Task { await model.observe() }
        #expect(await eventually { await service.openChatFeeds == 1 })
        await service.endFeeds()
        #expect(await eventually { await service.openChatFeeds == 2 })
        await service.push(chats: [.test("a")])
        #expect(await eventually { model.chats.map(\.id) == ["a"] })
        #expect(model.error == nil)
        observing.cancel()
    }

    @Test func aListThatGoesOnFailingShowsOneError() async {
        let service = FakeChatService()
        let model = ChatListModel(account: .test("me"), service: service, retryInterval: .milliseconds(5))
        let observing = Task { await model.observe() }
        #expect(await eventually { await service.openChatFeeds == 1 })
        await service.endFeeds(throwing: .other("one"))
        #expect(await eventually { model.error == .other("one") })
        model.error = nil
        for feeds in 2...4 {
            #expect(await eventually { await service.openChatFeeds == feeds })
            // MarmotKit updates a list it has just opened by itself, so that is no sign that it lasts.
            await service.push(chats: [.test("a")])
            await service.push(chats: [.test("a"), .test("b")])
            await service.endFeeds(throwing: .other("again"))
        }
        #expect(await eventually { await service.openChatFeeds == 5 })
        #expect(model.chats.count == 2)
        #expect(model.error == nil)
        observing.cancel()
    }

    @Test func aListIsOpenedAgainOnlyAfterAPause() async {
        let service = FakeChatService()
        let model = ChatListModel(account: .test("me"), service: service, retryInterval: .seconds(60))
        let observing = Task { await model.observe() }
        #expect(await eventually { await service.openChatFeeds == 1 })
        await service.endFeeds(throwing: .other("one"))
        #expect(await eventually { model.error == .other("one") })
        try? await Task.sleep(for: .milliseconds(50))
        #expect(await service.openChatFeeds == 1)
        observing.cancel()
        await observing.value
    }

    @Test func aListNobodyLooksAtIsNotOpenedAgain() async {
        let service = FakeChatService()
        let model = ChatListModel(account: .test("me"), service: service, retryInterval: .milliseconds(5))
        let observing = Task { await model.observe() }
        #expect(await eventually { await service.openChatFeeds == 1 })
        observing.cancel()
        await observing.value
        await service.endFeeds(throwing: .other("late"))
        try? await Task.sleep(for: .milliseconds(50))
        #expect(await service.openChatFeeds == 1)
        #expect(model.error == nil)
    }

    @Test func acceptingAndDecliningReachTheService() async {
        let service = FakeChatService()
        let model = ChatListModel(account: .test("me"), service: service)
        await model.accept(.test("g1", invitation: true))
        await model.decline(.test("g2", invitation: true))
        #expect(await service.accepted == ["g1"])
        #expect(await service.declined == ["g2"])
        #expect(model.answering == nil)
    }

    @Test func onlyAnAcceptedInvitationIsToldOfFirst() async {
        let service = FakeChatService()
        let told = Locked<[String]>([])
        let model = ChatListModel(account: .test("me"), service: service) { groupID in
            #expect(await service.accepted.isEmpty)
            told.change { $0.append(groupID) }
        }
        await model.decline(.test("g2", invitation: true))
        await model.accept(.test("g1", invitation: true))
        #expect(told.value == ["g1"])
        #expect(await service.accepted == ["g1"])
    }

    @Test func aRefusedAnswerIsShown() async {
        let service = FakeChatService()
        await service.set(failure: .other("no"))
        let model = ChatListModel(account: .test("me"), service: service)
        await model.accept(.test("g1", invitation: true))
        #expect(model.error == .other("no"))
    }
}

@MainActor
@Suite struct FeedTests {
    /// The errors said while a window that brings two updates and then fails was opened `count` times.
    private func errors(openings count: Int, proof: Duration) async -> [KannuError] {
        var openings = 0
        var errors: [KannuError] = []
        let following = Task {
            await Feed.follow(pause: .milliseconds(1), proof: proof) {
                openings += 1
                let failure = KannuError.other("\(openings)")
                return AsyncThrowingStream { window in
                    window.yield(1)
                    window.yield(2)
                    window.finish(throwing: failure)
                }
            } failed: {
                errors.append($0)
            } update: { (_: Int) in
            }
        }
        #expect(await eventually { openings > count })
        let said = errors
        following.cancel()
        await following.value
        return said
    }

    @Test func aFailureIsSaidAgainOnlyAfterAWindowHasLasted() async {
        #expect(await errors(openings: 5, proof: .seconds(3600)) == [.other("1")])
        #expect(await errors(openings: 2, proof: .zero).prefix(2) == [.other("1"), .other("2")])
    }
}

@MainActor
@Suite struct ConversationModelTests {
    private func model(_ service: FakeChatService) -> ConversationModel {
        ConversationModel(
            account: .test("me"), groupID: "g1", service: service, retryInterval: .milliseconds(5),
            draftPause: .milliseconds(20))
    }

    /// A model that follows a chat with these rows.
    private func open(
        _ service: FakeChatService, _ conversation: Conversation = .test(), feeds: Int = 1
    ) async -> (ConversationModel, Task<Void, Never>) {
        let model = model(service)
        let observing = Task { await model.observe() }
        #expect(await eventually { await service.openConversationFeeds == feeds })
        await service.push(conversation: conversation)
        #expect(await eventually { model.conversation != nil })
        return (model, observing)
    }

    private func own(_ id: String, _ text: String, _ delivery: ChatMessage.Delivery) -> ChatMessage {
        var message = ChatMessage.test(id, content: .text(text))
        message.isOwn = true
        message.delivery = delivery
        return message
    }

    @Test func sendingTrimsTheDraftAndClearsIt() async {
        let service = FakeChatService()
        let model = model(service)
        let observing = Task { await model.observe() }
        #expect(await eventually { await service.openConversationFeeds == 1 })
        await service.push(conversation: .test())
        #expect(await eventually { model.conversation != nil })
        model.draft = "  moi  \n"
        #expect(model.canSend)
        await model.send()
        #expect(await service.sentTexts == ["moi"])
        #expect(model.draft.isEmpty)
        observing.cancel()
    }

    @Test func theChatSaysWhetherARoomMayBeJoined() async {
        let service = FakeChatService()
        let model = model(service)
        #expect(!model.canJoinRoom)
        let observing = Task { await model.observe() }
        #expect(await eventually { await service.openConversationFeeds == 1 })
        await service.push(conversation: .test())
        #expect(await eventually { model.canJoinRoom })
        await service.push(conversation: .test(canSend: false))
        #expect(await eventually { !model.canJoinRoom })
        observing.cancel()
    }

    @Test func nothingIsSentBeforeMarmotKitAllowsIt() async {
        let service = FakeChatService()
        let model = model(service)
        let observing = Task { await model.observe() }
        #expect(await eventually { await service.openConversationFeeds == 1 })
        await service.push(conversation: .test(canSend: false))
        #expect(await eventually { model.conversation != nil })
        model.draft = "moi"
        #expect(!model.canSend)
        await model.send()
        #expect(await service.sentTexts.isEmpty)
        #expect(model.draft == "moi")
        observing.cancel()
    }

    @Test func aFailedSendPutsTheTextBack() async {
        let service = FakeChatService()
        let model = model(service)
        let observing = Task { await model.observe() }
        #expect(await eventually { await service.openConversationFeeds == 1 })
        await service.push(conversation: .test())
        #expect(await eventually { model.conversation != nil })
        await service.set(failure: .other("offline"))
        model.draft = "moi"
        await model.send()
        #expect(model.draft == "moi")
        #expect(model.error == .other("offline"))
        observing.cancel()
    }

    // MARK: The read marker

    @Test func theReadMarkerMovesOnceTheEndIsSeen() async {
        let service = FakeChatService()
        let (model, observing) = await open(service, .test(messages: [.test("m1"), .test("m2")], counted: ["m2"]))
        await model.looked(at: ["m1"], isAtEnd: false)
        await model.looked(at: ["m1", "m2"], isAtEnd: false)
        #expect(await service.readMarks.isEmpty)
        await model.looked(at: ["m2"], isAtEnd: true)
        await model.looked(at: ["m2"], isAtEnd: true)
        #expect(await service.readMarks == ["m2"])
        observing.cancel()
    }

    /// MarmotKit counts a new member as unread and takes no marker on a new name.
    @Test func aNewMemberIsReadThoughANewNameStandsAfterThem() async {
        let service = FakeChatService()
        let rows = ["m1", "added", "renamed"].map { ChatMessage.test($0) }
        let (model, observing) = await open(service, .test(messages: rows, counted: ["m1", "added"]))
        await model.looked(at: ["m1", "added", "renamed"], isAtEnd: true)
        #expect(await service.readMarks == ["m1", "added"])
        observing.cancel()
    }

    @Test func aTextThatComesLateAboveTheLastRowIsReadOnceItIsOnTheScreen() async {
        let service = FakeChatService()
        let (model, observing) = await open(
            service, .test(messages: [.test("m1"), .test("renamed")], counted: ["m1"]))
        await model.looked(at: ["m1", "renamed"], isAtEnd: true)
        await service.push(
            conversation: .test(messages: [.test("m1"), .test("late"), .test("renamed")], counted: ["late"]))
        #expect(await eventually { model.conversation?.messages.count == 3 })
        await model.looked(at: ["renamed"], isAtEnd: true)
        #expect(await service.readMarks == ["m1"])
        await model.looked(at: ["late", "renamed"], isAtEnd: true)
        #expect(await service.readMarks == ["m1", "late"])
        observing.cancel()
    }

    /// Such as a poll, which MarmotKit counts and no view draws yet.
    @Test func aHiddenRowIsReadWithTheOnesBeforeIt() async {
        let service = FakeChatService()
        let rows = ["m1", "added", "left"].map { ChatMessage.test($0) }
        let counted = ["m1", "poll", "added", "second poll", "left"]
        let (model, observing) = await open(service, .test(messages: rows, counted: counted))
        await model.looked(at: ["m1"], isAtEnd: true)
        #expect(await service.readMarks == ["m1", "poll"])
        await model.looked(at: ["left"], isAtEnd: true)
        #expect(await service.readMarks == ["m1", "poll", "second poll", "left"])
        observing.cancel()
    }

    // MARK: A window that ends

    @Test func onlyAChatNobodyReadsAnyLongerIsLeft() async {
        let service = FakeChatService()
        let (_, observing) = await open(service)
        await service.endFeeds()
        #expect(await eventually { await service.openConversationFeeds == 2 })
        #expect(await service.left.isEmpty)
        observing.cancel()
        await observing.value
        #expect(await service.left == ["g1"])
    }

    @Test func aChatMarmotKitClosedIsOpenedAgainAndShowsOneError() async {
        let service = FakeChatService()
        let (model, observing) = await open(service)
        await service.endFeeds(throwing: .other("one"))
        #expect(await eventually { model.error == .other("one") })
        model.error = nil
        #expect(await eventually { await service.openConversationFeeds == 2 })
        await service.endFeeds(throwing: .other("again"))
        #expect(await eventually { await service.openConversationFeeds == 3 })
        #expect(model.error == nil)
        await service.push(conversation: .test(messages: [.test("m1")]))
        #expect(await eventually { model.conversation?.messages.map(\.id) == ["m1"] })
        observing.cancel()
        await observing.value
        await service.endFeeds()
        try? await Task.sleep(for: .milliseconds(50))
        #expect(await service.openConversationFeeds == 3)
    }

    // MARK: Older messages

    private func texts(_ count: Int) -> [ChatMessage] { (0..<count).map { .test("t\($0)") } }

    @Test func aChatThatOpensOnVoiceRoomEventsReadsBackToAScreenfulOfMessages() async {
        let service = FakeChatService()
        await service.set(olderPages: [0, 0, 25, 15, 60])
        var opened = Conversation.test(messages: texts(3))
        opened.hasOlder = true
        let (_, observing) = await open(service, opened)
        #expect(await eventually { await service.olderReads == 4 })
        try? await Task.sleep(for: .milliseconds(50))
        #expect(await service.olderReads == 4)
        observing.cancel()
    }

    @Test func aFullScreenReadsOlderMessagesOnlyWhenAskedAndStopsAtTheFirst() async {
        let service = FakeChatService()
        await service.set(olderPages: [10, 5])
        var opened = Conversation.test(messages: texts(ConversationModel.screenful))
        opened.hasOlder = true
        let (model, observing) = await open(service, opened)
        try? await Task.sleep(for: .milliseconds(50))
        #expect(await service.olderReads == 0)
        model.loadOlder()
        model.loadOlder()
        // The two pages, and the read that finds nothing older.
        #expect(await eventually { await service.olderReads == 3 })
        try? await Task.sleep(for: .milliseconds(50))
        #expect(await service.olderReads == 3)
        opened.hasOlder = false
        await service.push(conversation: opened)
        #expect(await eventually { model.conversation?.hasOlder == false })
        model.loadOlder()
        try? await Task.sleep(for: .milliseconds(50))
        #expect(await service.olderReads == 3)
        observing.cancel()
    }

    @Test func messagesThatCannotBeReadAreSaidOnceUntilTheyCan() async {
        let service = FakeChatService()
        let (model, observing) = await open(service)
        for count in 1...2 {
            await service.push(conversation: .test(messages: texts(count), failure: .other("busy")))
            #expect(await eventually { model.conversation?.messages.count == count })
            #expect(model.error == .other("busy"))
            model.error = nil
            // The window moves on and they still cannot be read.
            await service.push(conversation: .test(messages: texts(count + 5), failure: .other("busy")))
            #expect(await eventually { model.conversation?.messages.count == count + 5 })
            #expect(model.error == nil)
            await service.push(conversation: .test())
            #expect(await eventually { model.conversation?.failure == nil })
        }
        observing.cancel()
    }

    @Test func olderMessagesThatFailTooAreNotSaidAgain() async {
        let service = FakeChatService()
        await service.set(olderFailure: .other("busy"))
        var conversation = Conversation.test(messages: texts(50), failure: .other("busy"))
        conversation.hasOlder = true
        let (model, observing) = await open(service, conversation)
        #expect(model.error == .other("busy"))
        model.error = nil
        model.loadOlder()
        #expect(await eventually { await service.olderReads == 1 })
        #expect(!(await eventually { model.error != nil }))
        observing.cancel()
    }

    // MARK: Messages that did not go out

    @Test func aFailedMessageIsStoredAsTheDraftThenDiscardedThenSentOnce() async {
        let service = FakeChatService()
        let failed = own("m1", "moi", .failed)
        let (model, observing) = await open(service, .test(messages: [failed]))
        model.draft = "next"
        await service.set(holdsSends: true)
        #expect(model.canSendAgain(failed))
        let first = Task { await model.sendAgain(failed) }
        #expect(await eventually { await service.discarded == ["m1"] })
        #expect(await service.draftsAtDiscard == ["moi\nnext"])
        #expect(!model.canSendAgain(failed))
        await model.sendAgain(failed)
        await model.delete(failed)
        await service.set(holdsSends: false)
        await first.value
        #expect(await service.sentTexts == ["moi"])
        #expect(await service.discarded == ["m1"])
        #expect(await service.draftsAtSend == ["moi\nnext"])
        #expect(model.draft == "next")
        #expect(await service.storedDrafts["g1"] == "next")
        observing.cancel()
    }

    /// MarmotKit gives a text sent twice within one second the same id.
    @Test func aMessageThatFailsAgainUnderTheSameIDIsSentAgain() async {
        let service = FakeChatService()
        let failed = own("m1", "moi", .failed)
        let (model, observing) = await open(service, .test(messages: [failed]))
        await model.sendAgain(failed)
        #expect(model.canSendAgain(failed))
        await model.sendAgain(failed)
        #expect(await service.sentTexts == ["moi", "moi"])
        observing.cancel()
    }

    @Test func aFailedMessageStaysWhenItCannotBeDiscardedYet() async {
        let service = FakeChatService()
        let failed = own("m1", "moi", .failed)
        let (model, observing) = await open(service, .test(messages: [failed]))
        await service.set(discardFailure: .notReady)
        await model.sendAgain(failed)
        #expect(await service.sentTexts.isEmpty)
        #expect(model.error == .notReady)
        #expect(model.canSendAgain(failed))
        #expect(model.draft.isEmpty)
        #expect(await service.storedDrafts["g1"] == nil)
        observing.cancel()
    }

    @Test func aMessageThatWentOutAfterAllIsNotSentAgain() async {
        let service = FakeChatService()
        let failed = own("m1", "moi", .failed)
        let (model, observing) = await open(service, .test(messages: [failed]))
        await service.set(discards: false)
        await model.sendAgain(failed)
        #expect(await service.sentTexts.isEmpty)
        #expect(model.error == nil)
        #expect(await service.storedDrafts["g1"] == nil)
        observing.cancel()
    }

    @Test func aTextIsNotDiscardedBeforeItIsStored() async {
        let service = FakeChatService()
        let failed = own("m1", "moi", .failed)
        let (model, observing) = await open(service, .test(messages: [failed]))
        await service.set(draftFailure: .other("full"))
        await model.sendAgain(failed)
        #expect(await service.discarded.isEmpty)
        #expect(await service.sentTexts.isEmpty)
        #expect(model.error == .other("full"))
        observing.cancel()
    }

    @Test func aDiscardedTextThatFailsAgainIsBackInTheMessageField() async {
        let service = FakeChatService()
        let failed = own("m1", "moi", .failed)
        let (model, observing) = await open(service, .test(messages: [failed]))
        model.draft = "next"
        await service.set(sendFailure: .other("offline"))
        await model.sendAgain(failed)
        #expect(await service.discarded == ["m1"])
        #expect(model.draft == "moi\nnext")
        #expect(await service.storedDrafts["g1"] == "moi\nnext")
        #expect(model.error == .other("offline"))
        observing.cancel()
    }

    @Test func aLostMessageIsSentAgainOnceAndNeverDiscarded() async {
        let service = FakeChatService()
        let lost = own("m1", "moi", .lost)
        let (model, observing) = await open(service, .test(messages: [lost]))
        await service.set(sendFailure: .other("offline"))
        await model.sendAgain(lost)
        // The row still holds the text, so the message field does not get it as well.
        #expect(model.draft.isEmpty)
        #expect(model.canSendAgain(lost))
        await service.set(sendFailure: nil)
        await model.sendAgain(lost)
        await model.sendAgain(lost)
        await model.delete(lost)
        #expect(await service.sentTexts == ["moi"])
        #expect(await service.draftsAtDiscard.isEmpty)
        observing.cancel()
    }

    @Test func onlyAMessageThatDidNotGoOutIsSentAgainOrDeleted() async {
        let service = FakeChatService()
        let rows = [own("m1", "a", .sent), own("m2", "b", .pending), .test("m3"), own("m4", "d", .failed)]
        let (model, observing) = await open(service, .test(messages: rows))
        #expect(rows.map(model.canSendAgain) == [false, false, false, true])
        for row in rows {
            if row.id != "m4" { await model.sendAgain(row) }
            await model.delete(row)
        }
        #expect(await service.sentTexts.isEmpty)
        #expect(await service.discarded == ["m4"])
        observing.cancel()
    }

    @Test func aFailedSendKeepsWhatWasWrittenMeanwhile() async {
        let service = FakeChatService()
        await service.set(draft: "first", inGroup: "g1")
        let (model, observing) = await open(service)
        #expect(await eventually { model.draft == "first" })
        await service.set(holdsSends: true)
        await service.set(sendFailure: .other("offline"))
        let sending = Task { await model.send() }
        #expect(await eventually { model.draft.isEmpty })
        model.draft = "second"
        // The text that is going out may come back, so the store keeps it too.
        await model.saveDraft()
        #expect(await service.storedDrafts["g1"] == "first\nsecond")
        await service.set(holdsSends: false)
        await sending.value
        #expect(model.draft == "first\nsecond")
        #expect(await service.storedDrafts["g1"] == "first\nsecond")
        observing.cancel()
    }

    @Test func twoMessagesSentAgainAtOnceAreBothStoredMeanwhile() async {
        let service = FakeChatService()
        let rows = [own("m1", "one", .failed), own("m2", "two", .failed)]
        let (model, observing) = await open(service, .test(messages: rows))
        await service.set(holdsSends: true)
        let first = Task { await model.sendAgain(rows[0]) }
        #expect(await eventually { await service.discarded == ["m1"] })
        let second = Task { await model.sendAgain(rows[1]) }
        #expect(await eventually { await service.discarded == ["m1", "m2"] })
        #expect(await service.storedDrafts["g1"] == "one\ntwo")
        await service.set(holdsSends: false)
        await first.value
        await second.value
        #expect(await service.sentTexts.sorted() == ["one", "two"])
        #expect(await service.storedDrafts.isEmpty)
        #expect(model.draft.isEmpty)
        observing.cancel()
    }

    /// The order the sends end in is not fixed, so each is tried some times.
    @Test(arguments: [false, true]) func textsThatFailComeBackInTheOrderTheyWereWritten(again: Bool) async {
        for _ in 0..<10 {
            let service = FakeChatService()
            let rows = [own("m1", "one", .failed), own("m2", "two", .failed)]
            let (model, observing) = await open(service, .test(messages: rows))
            await service.set(holdsSends: true)
            await service.set(sendFailure: .other("offline"))
            var sends: [Task<Void, Never>] = []
            for (count, row) in rows.enumerated() {
                if again {
                    sends.append(Task { await model.sendAgain(row) })
                    #expect(await eventually { await service.discarded.count == count + 1 })
                } else {
                    model.draft = ["one", "two"][count]
                    sends.append(Task { await model.send() })
                    #expect(await eventually { model.draft.isEmpty })
                }
            }
            await model.saveDraft()
            #expect(await service.storedDrafts["g1"] == "one\ntwo")
            await service.set(holdsSends: false)
            for send in sends { await send.value }
            #expect(model.draft == "one\ntwo")
            #expect(await service.storedDrafts["g1"] == "one\ntwo")
            observing.cancel()
        }
    }

    /// The first text waits for the second, which goes out.
    @Test func aTextThatFailedIsStoredWhileTheNextOneIsUnderWay() {
        let draft = ChatDraft()
        let (first, second) = (UUID(), UUID())
        draft.underWay = [(first, "one", false), (second, "two", false)]
        draft.text = "next"
        draft.failed(first)
        draft.ended(first)
        #expect(draft.stored == "one\ntwo\nnext")
        draft.ended(second)
        #expect(draft.text == "one\nnext")
        #expect(draft.stored == "one\nnext")
    }

    @Test func theReasonASendFailedIsShownBesideAnErrorOfTheChat() async {
        let service = FakeChatService()
        let failed = own("m1", "moi", .failed)
        let (model, observing) = await open(service, .test(messages: [failed]))
        await service.set(discardFailure: .other("delete"))
        for _ in 0..<2 { await model.delete(failed) }
        await service.set(sendFailure: .other("send"))
        model.draft = "hello"
        await model.send()
        #expect(model.error == .other("delete"))
        model.error = nil
        #expect(model.error == .other("send"))
        model.error = nil
        #expect(model.error == nil)
        observing.cancel()
    }

    /// MarmotKit's discard may have happened although its answer came too late.
    @Test func aTextWhoseDiscardFailedIsInTheMessageField() async {
        let service = FakeChatService()
        let failed = own("m1", "moi", .failed)
        let (model, observing) = await open(service, .test(messages: [failed]))
        await service.set(discardFailure: .other("late"))
        await model.sendAgain(failed)
        #expect(await service.sentTexts.isEmpty)
        #expect(model.draft == "moi")
        #expect(await service.storedDrafts["g1"] == "moi")
        #expect(model.error == .other("late"))
        observing.cancel()
    }

    // MARK: A chat left during a send

    @Test func aChatOpenedAgainDuringItsOwnSendDoesNotShowTheTextAsADraft() async {
        let service = FakeChatService()
        await service.set(draft: "hello", inGroup: "g1")
        let failed = own("m1", "moi", .failed)
        let (left, observing) = await open(service, .test(messages: [failed]))
        #expect(await eventually { left.draft == "hello" })
        await service.set(holdsSends: true)
        let sends = [Task { await left.send() }, Task { await left.sendAgain(failed) }]
        #expect(await eventually { await service.discarded == ["m1"] })
        observing.cancel()
        let (model, observingAgain) = await open(service, .test(messages: [failed]), feeds: 2)
        #expect(model.draft.isEmpty)
        #expect(!model.canSendAgain(failed))
        await service.set(holdsSends: false)
        for send in sends { await send.value }
        #expect(await service.sentTexts.sorted() == ["hello", "moi"])
        #expect(model.draft.isEmpty)
        observingAgain.cancel()
        await observingAgain.value
        #expect(await service.storedDrafts.isEmpty)
    }

    @Test func aSendThatFailsAfterTheChatWasOpenedAgainIsSaidThere() async {
        let service = FakeChatService()
        let (left, observing) = await open(service)
        await service.set(holdsSends: true)
        await service.set(sendFailure: .other("offline"))
        left.draft = "hello"
        let sending = Task { await left.send() }
        #expect(await eventually { left.draft.isEmpty })
        observing.cancel()
        let (model, observingAgain) = await open(service, feeds: 2)
        model.draft = "next"
        await service.set(holdsSends: false)
        await sending.value
        #expect(model.draft == "hello\nnext")
        #expect(model.error == .other("offline"))
        model.error = nil
        #expect(left.error == nil)
        observingAgain.cancel()
        await observingAgain.value
        #expect(await service.storedDrafts["g1"] == "hello\nnext")
    }

    @Test func aQuitWaitsForASendUnderWay() async {
        let service = FakeChatService()
        let model = model(service)
        let closing = ClosingWork()
        let view = Task { await closing.run { await model.observe() } }
        #expect(await eventually { await service.openConversationFeeds == 1 })
        await service.push(conversation: .test())
        #expect(await eventually { model.conversation != nil })
        await service.set(holdsSends: true)
        model.draft = "moi"
        let sending = Task { await model.send() }
        #expect(await eventually { model.draft.isEmpty })
        model.draft = "next"
        let quitting = Task { await closing.finish(within: .seconds(60)) }
        // Whatever comes of the send, the store has both texts by now.
        #expect(await eventually { await service.storedDrafts["g1"] == "moi\nnext" })
        try? await Task.sleep(for: .milliseconds(50))
        #expect(!closing.isIdle)
        await service.set(holdsSends: false)
        await quitting.value
        #expect(await service.sentTexts == ["moi"])
        #expect(await service.storedDrafts["g1"] == "next")
        await sending.value
        await view.value
    }

    // MARK: Drafts

    @Test func whatWasTypedOverADraftThatCouldNotBeReadIsKeptWithIt() async {
        let service = FakeChatService()
        await service.set(draft: "stored", inGroup: "g1")
        await service.set(draftFailure: .other("busy"))
        let (model, observing) = await open(service)
        model.draft = "typed"
        await service.set(draftFailure: nil)
        observing.cancel()
        await observing.value
        #expect(await service.storedDrafts["g1"] == "stored\ntyped")
    }

    @Test func aDraftIsKeptWhenTheChatIsLeftAndIsThereAgain() async {
        let service = FakeChatService()
        let (model, observing) = await open(service)
        model.draft = "half a"
        observing.cancel()
        await observing.value
        #expect(await service.storedDrafts == ["g1": "half a"])
        let again = self.model(service)
        let observingAgain = Task { await again.observe() }
        #expect(await eventually { again.draft == "half a" })
        observingAgain.cancel()
    }

    @Test func aDraftIsStoredOnceTheTypingRests() async {
        let service = FakeChatService()
        let (model, observing) = await open(service)
        model.draft = "h"
        let first = Task { await model.draftChanged() }
        model.draft = "half"
        first.cancel()
        await first.value
        #expect(await service.storedDrafts.isEmpty)
        await model.draftChanged()
        #expect(await service.storedDrafts == ["g1": "half"])
        observing.cancel()
    }

    @Test func aSentDraftIsGone() async {
        let service = FakeChatService()
        await service.set(draft: "half a", inGroup: "g1")
        let (model, observing) = await open(service)
        #expect(await eventually { model.draft == "half a" })
        await model.send()
        #expect(await service.sentTexts == ["half a"])
        #expect(await service.storedDrafts.isEmpty)
        observing.cancel()
    }

    @Test func aStoredDraftIsNotOverwrittenBeforeItIsRead() async {
        let service = FakeChatService()
        await service.set(draft: "stored", inGroup: "g1")
        await service.set(draftFailure: .other("busy"))
        let (model, observing) = await open(service)
        model.draft = "typed"
        await service.set(draftFailure: nil)
        await model.saveDraft()
        #expect(await service.storedDrafts["g1"] == "stored")
        await service.endFeeds()
        #expect(await eventually { model.draft == "stored\ntyped" })
        observing.cancel()
    }
}

@MainActor
@Suite struct GroupModelTests {
    @Test func aKeyIsAddedOnceAndNeverYourOwn() async {
        let entry = MemberEntry(account: .test("me"), service: FakeChatService())
        entry.reference = "hello"
        #expect(await entry.add() == false)
        #expect(entry.problem == .notAKey)
        entry.reference = "npub1me"
        #expect(await entry.add() == false)
        #expect(entry.problem == .isYourself)
        entry.reference = " npub1bob "
        #expect(await entry.add())
        #expect(entry.reference.isEmpty)
        #expect(entry.problem == nil)
        entry.reference = "npub1bob"
        #expect(await entry.add() == false)
        #expect(entry.problem == .alreadyListed)
        #expect(entry.members.map(\.id) == ["bob"])
        entry.remove(entry.members[0])
        #expect(entry.members.isEmpty)
    }

    @Test func creatingAGroupAddsTheKeyStillInTheField() async {
        let service = FakeChatService()
        let model = NewGroupModel(account: .test("me"), service: service)
        #expect(!model.canCreate)
        model.name = " Sauna "
        model.entry.reference = "npub1bob"
        await model.create()
        let created = await service.createdGroups
        #expect(created.count == 1)
        #expect(created.first?.name == "Sauna")
        #expect(created.first?.members.map(\.id) == ["bob"])
        #expect(model.createdGroupID == "group-1")
        #expect(model.notAdded.isEmpty)
    }

    @Test func aTypoInTheFieldStopsTheCreation() async {
        let service = FakeChatService()
        let model = NewGroupModel(account: .test("me"), service: service)
        model.name = "Sauna"
        model.entry.reference = "bob"
        await model.create()
        #expect(await service.createdGroups.isEmpty)
        #expect(model.entry.problem == .notAKey)
    }

    @Test func noGroupIsCreatedWhenNobodyNamedCanBeAdded() async {
        let service = FakeChatService()
        await service.set(memberOutcomes: [.notReachable])
        let model = NewGroupModel(account: .test("me"), service: service)
        model.name = "Sauna"
        model.entry.reference = "npub1bob"
        await model.create()
        #expect(model.createdGroupID == nil)
        #expect(model.notAdded == [MemberOutcome(id: "bob", status: .notReachable)])
    }

    @Test func anInvitationReportsWhoCouldNotBeAdded() async {
        let service = FakeChatService()
        await service.set(memberOutcomes: [.added, .needsAppUpdate])
        let model = InviteModel(account: .test("me"), groupID: "g1", service: service)
        #expect(!model.canInvite)
        model.entry.reference = "npub1bob"
        await model.entry.add()
        model.entry.reference = "npub1carol"
        await model.invite()
        #expect(await service.invited.first?.map(\.id) == ["bob", "carol"])
        #expect(model.notAdded == [MemberOutcome(id: "carol", status: .needsAppUpdate)])
        #expect(!model.isDone)
    }
}

@MainActor
@Suite struct ConnectionModelTests {
    /// Hands out these looks, and returns once the model has seen them all.
    private func look(_ connections: [Bool], _ service: FakeChatService) async {
        let looks = await service.connectionLooks
        await service.add(connections: connections)
        #expect(await eventually { await service.connectionLooks == max(looks, 1) + connections.count })
    }

    @Test func onlyALossThatLastsIsShownAndItGoesWithTheFirstRelay() async {
        let service = FakeChatService()
        let model = ConnectionModel(service: service, interval: .milliseconds(5), patience: 4, now: { .distantPast })
        let observing = Task { await model.observe() }
        await look([false, false, false], service)
        #expect(!model.isLost)
        await look([true, false, false, false], service)
        #expect(!model.isLost)
        await look([false], service)
        #expect(model.isLost)
        await look([false], service)
        #expect(model.isLost)
        await look([true], service)
        #expect(!model.isLost)
        observing.cancel()
    }

    @Test func aReturnIsToldOnceAlsoAfterAShortBreakOrASleep() async {
        let service = FakeChatService()
        let clock = TestClock(Date(timeIntervalSince1970: 0))
        var returns = 0
        let model = ConnectionModel(
            service: service, interval: .milliseconds(5), patience: 4, now: { clock.now }, cameBack: { returns += 1 })
        let observing = Task { await model.observe() }
        await look([true, true], service)
        #expect(returns == 0)
        await look([false], service)
        #expect(returns == 0)
        await look([true, true], service)
        #expect(!model.isLost)
        #expect(await eventually { returns == 1 })
        await look([false, false, false, false, false, true], service)
        #expect(await eventually { returns == 2 })
        clock.advance(by: 60)
        await look([true, true, true], service)
        #expect(returns == 3)
        observing.cancel()
    }

    @Test func aLossThatIsShownStaysAfterAPauseUntilARelayIsThere() async {
        let service = FakeChatService()
        let clock = TestClock(Date(timeIntervalSince1970: 0))
        let model = ConnectionModel(service: service, interval: .milliseconds(5), patience: 4, now: { clock.now })
        let observing = Task { await model.observe() }
        await look([false, false, false, false], service)
        #expect(model.isLost)
        clock.advance(by: 60)
        for _ in 0..<3 {
            await look([false], service)
            #expect(model.isLost)
        }
        await look([true], service)
        #expect(!model.isLost)
        observing.cancel()
    }

    @Test func thePauseOfASleepingDeviceStartsTheCountAgain() async {
        let service = FakeChatService()
        let clock = TestClock(Date(timeIntervalSince1970: 0))
        let model = ConnectionModel(service: service, interval: .milliseconds(5), patience: 4, now: { clock.now })
        let observing = Task { await model.observe() }
        await look([false, false], service)
        // The next look is under way already, so the one after it is the first to see the pause.
        clock.advance(by: 60)
        await look([false, false, false], service)
        #expect(!model.isLost)
        await look([false, false], service)
        #expect(model.isLost)
        observing.cancel()
    }
}

@MainActor
@Suite struct ClosingWorkTests {
    @Test func finishingWaitsForTheLastStepOfWhatItCancels() async {
        let work = ClosingWork()
        #expect(work.isIdle)
        var left = false
        let running = Task {
            await work.run {
                try? await Task.sleep(for: .seconds(60))
                // The last step runs in a task of its own, as a room's leave does, since this one is cancelled.
                await Task { try? await Task.sleep(for: .milliseconds(50)) }.value
                left = true
            }
        }
        #expect(await eventually { !work.isIdle })
        await work.finish(within: .seconds(10))
        #expect(left)
        #expect(work.isIdle)
        await running.value
    }

    @Test func aViewThatGoesAwayCancelsItsWork() async {
        let work = ClosingWork()
        var wasCancelled = false
        let running = Task {
            await work.run {
                try? await Task.sleep(for: .seconds(60))
                wasCancelled = Task.isCancelled
            }
        }
        #expect(await eventually { !work.isIdle })
        running.cancel()
        await running.value
        #expect(wasCancelled)
        #expect(work.isIdle)
    }

    @Test func workThatHangsHoldsTheQuitBackOnlySoLong() async {
        let work = ClosingWork()
        let hanging = Task { await work.run { await Task { try? await Task.sleep(for: .seconds(3)) }.value } }
        #expect(await eventually { !work.isIdle })
        let start = ContinuousClock.now
        await work.finish(within: .milliseconds(100))
        #expect(ContinuousClock.now - start < .seconds(2))
        #expect(!work.isIdle)
        hanging.cancel()
    }
}
