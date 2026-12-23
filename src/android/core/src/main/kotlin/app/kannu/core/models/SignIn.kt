package app.kannu.core.models

/**
 * MarmotKit's checks on an existing key before it may chat, as one complete state. Every update
 * replaces the previous one.
 */
data class SignInProgress(
    val accountId: String,
    val revision: ULong,
    val recoveryEpoch: String?,
    val isReady: Boolean,
    val steps: List<Step>,
    val proposal: Proposal?,
    val otherDevices: OtherDevices?,
) {
    enum class StepKind { Profile, Follows, Relays, InboxRelays, DeviceNotice, KeyPackage }

    enum class Status { Pending, Checking, Passed, NeedsInput, Failed, Skipped }

    /**
     * What the user may do about a step. MarmotKit offers more (editing relays, profile and
     * follows by hand); those are not built yet and are left out here.
     */
    enum class Action { Retry, ContinueWithout, UseRecommendedRelays, ContinueAnyway }

    enum class Problem { Missing, Unreachable, Refused, Invalid, Other }

    data class Step(
        val kind: StepKind,
        val status: Status,
        val actions: List<Action>,
        val problems: List<Problem>,
    )

    /**
     * A change to the account's published relay list that MarmotKit prepared and will sign only
     * after the user approves it.
     */
    data class Proposal(
        val step: StepKind,
        val relays: List<String>,
        /** True when a relay that could hold a newer list did not answer. */
        val isInconclusive: Boolean,
    )

    /**
     * What the search for the account's other installations found. None of the three proves that
     * there is or is not another device.
     */
    enum class OtherDevices { NoneFound, Possible, Unknown }

    /** True when the checks stopped and wait for the user. */
    val needsUser: Boolean
        get() = proposal != null ||
            steps.any { it.status == Status.NeedsInput || it.status == Status.Failed }
}

sealed interface SignInCommand {
    data class Retry(val step: SignInProgress.StepKind) : SignInCommand
    data class ContinueWithout(val step: SignInProgress.StepKind) : SignInCommand
    data class UseRecommendedRelays(val step: SignInProgress.StepKind) : SignInCommand
    data object ApproveProposal : SignInCommand
    data object DiscardProposal : SignInCommand
    data object AcknowledgeDeviceNotice : SignInCommand
}
