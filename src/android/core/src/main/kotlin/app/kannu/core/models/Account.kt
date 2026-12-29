package app.kannu.core.models

data class Account(
    /** The Nostr public key in hex. */
    val id: String,
    /** What MarmotKit calls the account in every account-scoped call. */
    val reference: String,
    val npub: String,
    val displayName: String,
)

/**
 * How far a new account's relay lists and first KeyPackage have been published. Nobody can invite
 * the account before [NetworkReady].
 */
enum class AccountSetupState { Initializing, LocalReady, Publishing, NetworkReady, RecoveryRequired }

/** What signing out left behind. */
data class SignOutResult(
    /**
     * The chats whose other members still see the account in them: MarmotKit could not reach them in
     * time, or the account is their only admin, who cannot leave.
     */
    val groupsNotLeft: Int = 0,
    /** The chats that this device could not leave and that another device of the account is in. */
    val groupsOfOtherDevice: Int = 0,
    /** True when a relay may still offer this device's KeyPackage to whoever invites the account. */
    val isKeyPackageLeft: Boolean = false,
    /** True when the account's other devices could not be told, so they may still list this one. */
    val areDevicesNotReached: Boolean = false,
    /** False when something of the account may still be on the device. */
    val isRemoved: Boolean = true,
    /**
     * True when chats may still list the account beyond those counted: the app was ended before
     * MarmotKit's answer, no relay was reached, or MarmotKit could not read its chats.
     */
    val areGroupsUnsure: Boolean = false,
    /**
     * True when some chat may not have heard that the account's location share ended, so that the last
     * position can stay readable there for up to a day.
     */
    val isSharingUntold: Boolean = false,
) {
    val isComplete: Boolean get() = this == SignOutResult()

    companion object {
        /** What is known while MarmotKit signs out. */
        val interrupted = SignOutResult(isKeyPackageLeft = true, isRemoved = false, areGroupsUnsure = true)
    }
}

/** The chats that signing out would leave with an admin nobody can act as. */
data class OnlyAdminChats(
    val titles: List<ChatTitle>,
    /** False when some chat could not be read, so the list may lack one. */
    val isComplete: Boolean,
)

data class Member(val id: String, val npub: String)

/** An account in a group, with the name its profile gives it. */
data class GroupMember(val id: String, val displayName: String)

/** Whether an account named in a new group or an invitation could be added. */
data class MemberOutcome(val id: String, val status: Status) {
    enum class Status {
        Added,

        /**
         * The account has published no usable KeyPackage: it has not set up a Marmot app, or only
         * an outdated one.
         */
        NotReachable,
        NeedsAppUpdate,
        NoInboxRelay,

        /** The lookup ran out of time or relays, so nothing is known to be missing. */
        LookupIncomplete,
    }
}

data class GroupCreation(
    /** Null when members were named and none of them could be added: no group was created. */
    val groupId: String?,
    val outcomes: List<MemberOutcome>,
)
