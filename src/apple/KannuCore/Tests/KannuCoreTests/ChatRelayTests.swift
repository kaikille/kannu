import Foundation
import KannuTesting
import Testing

@testable import KannuCore

/// The chat's own calls against a real MarmotKit: rows from before its window, drafts and the
/// read marker. It sends hundreds of events, so it runs like RelayIntegrationTests but only when
/// KANNU_TEST_RELAYS names relays on this Mac.
@Suite(
    .enabled(if: ProcessInfo.processInfo.environment["KANNU_RELAY_TESTS"] == "1" && TestRoots.relaysAreOnThisDevice),
    .serialized)
struct ChatRelayTests {
    @Test(.timeLimit(.minutes(5)))
    func textsFromBeforeAFullWindowOfEventsAreRead() async throws {
        let roots = try TestRoots()
        defer { roots.remove() }
        let client = try KannuClient(configuration: roots.configuration("alice"), secretStore: MemorySecretStore())
        try await closing(client) {
            let (account, groupID) = try await group(client)
            var texts = (0..<5).map { "text \($0)" }
            for text in texts { try await client.sendText(text, toGroup: groupID, account: account) }
            try await nextSecond()
            for number in 0..<230 {
                try await client.sendGroupEvent(
                    kind: 4242, content: "\(number)", tags: [], toGroup: groupID, account: account)
            }
            let view = Latest(try await client.conversation(inGroup: groupID, account: account))
            func shown() async -> [String] {
                let messages = await view.value?.messages ?? []
                return messages.compactMap { if case .text(let text) = $0.content { text } else { nil } }.sorted()
            }
            try await waitUntil("the window opens on events alone") {
                let isEmpty = await shown().isEmpty
                return await view.value?.hasOlder == true && isEmpty
            }
            while try await client.loadOlder(inGroup: groupID, account: account) != nil {}
            try await waitUntil("the texts are there") { await shown() == texts }
            #expect(await view.value?.hasOlder == false)

            // A row from before the window changes in the store.
            let first = try #require(await view.value?.messages.first { $0.content == .text("text 0") })
            _ = try await client.marmot.deleteMessage(
                accountRef: account.reference, groupIdHex: groupID, targetMessageId: first.id)
            try await waitUntil("the deleted text is gone") {
                await view.value?.messages.first { $0.id == first.id }?.content == .deleted
            }
            texts.removeFirst()
            #expect(await shown() == texts)

            try await nextSecond()
            // New rows push others out of the window, which stay in the chat.
            for number in 0..<30 {
                try await client.sendText("late \(number)", toGroup: groupID, account: account)
            }
            let all = ((0..<30).map { "late \($0)" } + texts).sorted()
            try await waitUntil("every text is shown once") { await shown() == all }
            try await nextSecond()

            // The app opens it through its model, which reads back by itself.
            for number in 230..<460 {
                try await client.sendGroupEvent(
                    kind: 4242, content: "\(number)", tags: [], toGroup: groupID, account: account)
            }
            let model = await ConversationModel(account: account, groupID: groupID, service: client)
            let observing = Task { await model.observe() }
            try await waitUntil("the chat opens with its texts") {
                await textCount(in: model) == 34
            }
            observing.cancel()
            await observing.value
            #expect(await model.error == nil)
        }
    }

    @Test(.timeLimit(.minutes(5)))
    func theOlderMessagesStayWhenMarmotKitRestartsTheAccount() async throws {
        let roots = try TestRoots()
        defer { roots.remove() }
        let client = try KannuClient(configuration: roots.configuration("alice"), secretStore: MemorySecretStore())
        try await closing(client) {
            let (account, groupID) = try await group(client)
            for number in 0..<230 {
                try await client.sendText("text \(number)", toGroup: groupID, account: account)
            }
            let model = await ConversationModel(account: account, groupID: groupID, service: client)
            let observing = Task { await model.observe() }
            try await waitUntil("the window is full") { await textCount(in: model) == 200 }
            await model.loadOlder()
            try await waitUntil("the older messages are read") { await textCount(in: model) == 230 }
            for restart in 1...3 {
                try await nextSecond()
                _ = try await client.marmot.signOut(accountRef: account.reference, deleteKeyPackages: false)
                _ = try await client.marmot.signInAccount(accountRef: account.reference)
                try await waitUntil("a message goes out again") {
                    (try? await client.sendText("after \(restart)", toGroup: groupID, account: account)) != nil
                }
                try await waitUntil("the chat is open again") {
                    await model.conversation?.messages.last?.content == .text("after \(restart)")
                }
                #expect(await textCount(in: model) == 230 + restart)
                #expect(await model.error == nil)
            }

            // Left while its window is closed, so nothing is kept for the next reader.
            _ = try await client.marmot.signOut(accountRef: account.reference, deleteKeyPackages: false)
            try await nextSecond()
            observing.cancel()
            await observing.value
            _ = try await client.marmot.signInAccount(accountRef: account.reference)
            let again = await ConversationModel(account: account, groupID: groupID, service: client)
            let observingAgain = Task { await again.observe() }
            try await waitUntil("the chat opens at its newest messages") { await again.conversation != nil }
            #expect(await textCount(in: again) == 200)
            observingAgain.cancel()
            await observingAgain.value
        }
    }

    @Test(.timeLimit(.minutes(5)))
    func aDraftIsStoredShownInTheListAndCleared() async throws {
        let roots = try TestRoots()
        defer { roots.remove() }
        let client = try KannuClient(configuration: roots.configuration("alice"), secretStore: MemorySecretStore())
        try await closing(client) {
            let (account, groupID) = try await group(client)
            let chats = Latest(try await client.chats(of: account))
            try await client.sendText("sent", toGroup: groupID, account: account)
            #expect(try await client.draft(inGroup: groupID, account: account) == "")
            for text in ["half", "half a", "half a **thought**\n"] {
                try await client.saveDraft(text, inGroup: groupID, account: account)
                #expect(try await client.draft(inGroup: groupID, account: account) == text)
            }
            try await waitUntil("the list shows the draft and keeps the message") {
                let chat = await chats.value?.first { $0.id == groupID }
                return chat?.draft?.hasPrefix("half a **thought**") == true && chat?.preview?.content == .text("sent")
            }
            try await client.saveDraft(" \n", inGroup: groupID, account: account)
            #expect(try await client.draft(inGroup: groupID, account: account) == "")
            try await waitUntil("the draft leaves the list") {
                let chat = await chats.value?.first { $0.id == groupID }
                return chat != nil && chat?.draft == nil
            }

            let model = await ConversationModel(account: account, groupID: groupID, service: client)
            let observing = Task { await model.observe() }
            try await waitUntil("the chat may send") { await model.conversation?.canSend == true }
            await MainActor.run { model.draft = "from the field" }
            await model.saveDraft()
            #expect(try await client.draft(inGroup: groupID, account: account) == "from the field")
            await model.send()
            #expect(try await client.draft(inGroup: groupID, account: account) == "")
            #expect(await model.error == nil)
            observing.cancel()
            await observing.value
        }
    }

    @Test(.timeLimit(.minutes(5)))
    func aNewMemberAsTheLastRowIsMarkedRead() async throws {
        let roots = try TestRoots()
        defer { roots.remove() }
        let alice = try KannuClient(configuration: roots.configuration("alice"), secretStore: MemorySecretStore())
        let bob = try KannuClient(configuration: roots.configuration("bob"), secretStore: MemorySecretStore())
        let carol = try KannuClient(configuration: roots.configuration("carol"), secretStore: MemorySecretStore())
        try await closing(alice, bob, carol) {
            let (aliceAccount, groupID) = try await group(alice)
            let bobAccount = try await published(bob)
            let carolAccount = try await published(carol)
            let chats = Latest(try await bob.chats(of: bobAccount))
            let aliceChats = Latest(try await alice.chats(of: aliceAccount))
            func chat() async -> Chat? { await chats.value?.first { $0.id == groupID } }
            let bobMember = try await alice.resolveMember(bobAccount.npub)
            _ = try await alice.invite([bobMember], toGroup: groupID, account: aliceAccount)
            try await waitUntil("Bob is invited") { await chat()?.isInvitation == true }
            try await bob.acceptInvitation(toGroup: groupID, account: bobAccount)
            try await nextSecond()
            // Alice made the group and has neither opened it nor written in it.
            try await bob.sendText("hei", toGroup: groupID, account: bobAccount)
            try await waitUntil("Alice's list counts the text") {
                await aliceChats.value?.first { $0.id == groupID }?.unreadCount == 1
            }
            try await nextSecond()
            try await alice.sendText("moi", toGroup: groupID, account: aliceAccount)
            try await waitUntil("Bob's list counts the text") {
                let chat = await chat()
                return chat?.preview?.content == .text("moi") && chat?.unreadCount == 1
            }
            let model = await ConversationModel(account: bobAccount, groupID: groupID, service: bob)
            let observing = Task { await model.observe() }
            try await waitUntil("the chat shows the text") {
                await model.conversation?.messages.last?.content == .text("moi")
            }
            await lookedAtAll(of: model)
            let carolMember = try await alice.resolveMember(carolAccount.npub)
            _ = try await alice.invite([carolMember], toGroup: groupID, account: aliceAccount)
            try await waitUntil("Bob's list counts the new member") { await chat()?.unreadCount == 1 }
            try await waitUntil("the last row is the new member") {
                guard case .system = await model.conversation?.messages.last?.content else { return false }
                return true
            }
            // MarmotKit takes no marker on the row after it.
            try await nextSecond()
            _ = try await alice.marmot.updateGroupProfile(
                accountRef: aliceAccount.reference, groupIdHex: groupID, name: "Renamed", description: nil)
            try await waitUntil("the last row is the new name") {
                guard case .system(let event) = await model.conversation?.messages.last?.content else { return false }
                return event.kind == .groupRenamed
            }
            await lookedAtAll(of: model)
            try await waitUntil("nothing is unread") { await chat()?.unreadCount == 0 }

            // Carol has only accepted the invitation.
            let carolChats = Latest(try await carol.chats(of: carolAccount))
            func carolChat() async -> Chat? { await carolChats.value?.first { $0.id == groupID } }
            try await waitUntil("Carol is invited") { await carolChat()?.isInvitation == true }
            try await carol.acceptInvitation(toGroup: groupID, account: carolAccount)
            try await nextSecond()
            try await alice.sendText("terve", toGroup: groupID, account: aliceAccount)
            try await waitUntil("Carol's list counts the text") {
                let chat = await carolChat()
                return chat?.preview?.content == .text("terve") && chat?.unreadCount == 1
            }

            try await nextSecond()
            _ = try await alice.marmot.createPoll(
                accountRef: aliceAccount.reference, groupIdHex: groupID, question: "When?", options: ["Now", "Later"],
                pollType: .singleChoice, endsAt: nil)
            try await waitUntil("Bob's list counts the text and the poll") { await chat()?.unreadCount == 2 }
            try await waitUntil("a poll no view draws is read too") {
                await lookedAtAll(of: model)
                return await chat()?.unreadCount == 0
            }
            observing.cancel()
            await observing.value
        }
    }

    /// As a person who sees the whole chat.
    @MainActor
    private func lookedAtAll(of model: ConversationModel) async {
        await model.looked(at: Set(model.conversation?.messages.map(\.id) ?? []), isAtEnd: true)
    }

    @MainActor
    private func textCount(in model: ConversationModel) -> Int {
        model.conversation?.messages.count { if case .text = $0.content { true } else { false } } ?? 0
    }

    /// MarmotKit orders the rows of one second by their ids, not by when they were sent.
    private func nextSecond() async throws { try await Task.sleep(for: .milliseconds(1100)) }

    private func published(_ client: KannuClient) async throws -> Account {
        try await client.start()
        let account = try await client.createAccount()
        try await waitUntil("an account is published") {
            try await client.setupState(of: account) == .networkReady
        }
        return account
    }

    private func group(_ client: KannuClient) async throws -> (Account, String) {
        let account = try await published(client)
        let creation = try await client.createGroup(named: "Kannu chat test", members: [], account: account)
        return (account, try #require(creation.groupID))
    }

    private func closing(_ clients: KannuClient..., body: () async throws -> Void) async throws {
        do {
            try await body()
        } catch {
            for client in clients { try? await client.close() }
            throw error
        }
        for client in clients { try await client.close() }
    }
}
