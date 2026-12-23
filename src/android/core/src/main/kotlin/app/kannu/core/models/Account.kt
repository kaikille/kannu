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
    val groupsNotLeft: Int,
    /** True when a relay may still offer the account's KeyPackage to whoever invites it. */
    val isKeyPackageLeft: Boolean,
    /** True when the account's other devices could not be told, so they may still list this one. */
    val areDevicesNotReached: Boolean,
    /** False when something of the account may still be on the device. */
    val isRemoved: Boolean,
    /** True when no account was left, so the whole storage went and the service is closed. */
    val isStorageClosed: Boolean = false,
) {
    val isComplete: Boolean get() = groupsNotLeft == 0 && !isKeyPackageLeft && !areDevicesNotReached && isRemoved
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
