import Foundation

/// Follows one of MarmotKit's live windows for as long as its view is there.
@MainActor
enum Feed {
    /// Opens the window again, after a pause, whenever it ends or fails: MarmotKit closes one for
    /// good when it restarts an account. `failed` hears of the first failure in a row only, and a
    /// row of failures ends once a window has stayed open for as long as `proof`.
    static func follow<Value: Sendable>(
        pause: Duration, proof: Duration = .seconds(10), open: () async throws -> AsyncThrowingStream<Value, Error>,
        failed: (KannuError) -> Void, update: (Value) -> Void
    ) async {
        var isFailing = false
        while !Task.isCancelled {
            var opened: ContinuousClock.Instant?
            var failure: KannuError?
            do {
                let window = try await open()
                opened = .now
                for try await value in window { update(value) }
            } catch KannuError.notReady {
                // MarmotKit is still preparing the window, as after a first start, or closed it.
            } catch {
                failure = SessionModel.kannuError(error)
            }
            if let opened, .now - opened >= proof { isFailing = false }
            if let failure, !Task.isCancelled {
                if !isFailing { failed(failure) }
                isFailing = true
            }
            try? await Task.sleep(for: pause)
        }
    }
}
