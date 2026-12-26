package app.kannu.android.views

import androidx.annotation.StringRes
import androidx.compose.runtime.Composable
import androidx.compose.ui.res.stringResource
import app.kannu.android.R
import app.kannu.core.calls.CallAudioState
import app.kannu.core.calls.CallDevice
import app.kannu.core.calls.CallLinkState
import app.kannu.core.client.KannuError
import app.kannu.core.models.AccountSetupState
import app.kannu.core.models.Chat
import app.kannu.core.models.ChatMessage
import app.kannu.core.models.ChatTitle
import app.kannu.core.models.MemberOutcome
import app.kannu.core.models.SignInCommand
import app.kannu.core.models.SignInProgress
import app.kannu.core.viewmodels.MemberEntry
import app.kannu.core.viewmodels.VoiceRoomModel

val KannuError.text: String
    @Composable get() = when (this) {
        KannuError.StorageBusy -> stringResource(R.string.error_storage_busy)
        KannuError.AccountUnreadable -> stringResource(R.string.error_account_unreadable)
        KannuError.StorageNotWritable -> stringResource(R.string.error_storage_not_writable)
        KannuError.InvalidMemberReference -> stringResource(R.string.error_member_reference)
        KannuError.InvalidSecretKey -> stringResource(R.string.error_secret_key)
        KannuError.AccountAlreadyOnDevice -> stringResource(R.string.error_account_exists)
        KannuError.NotReady -> stringResource(R.string.error_not_ready)
        KannuError.MicrophoneDenied -> stringResource(R.string.error_microphone)
        is KannuError.Other -> stringResource(R.string.error_other, description)
    }

val ChatTitle.text: String
    @Composable get() = when (this) {
        is ChatTitle.Named -> name
        is ChatTitle.UnnamedGroup -> memberCount?.let { stringResource(R.string.title_group_of, it) }
            ?: stringResource(R.string.title_unnamed)
        ChatTitle.Unavailable -> stringResource(R.string.title_unavailable)
    }

val ChatMessage.Content.text: String
    @Composable get() = when (this) {
        is ChatMessage.Content.Text -> text
        is ChatMessage.Content.System -> event.text
        ChatMessage.Content.Deleted -> stringResource(R.string.message_deleted)
    }

val Chat.Preview.text: String
    @Composable get() {
        val name = senderName
        return when {
            content !is ChatMessage.Content.Text -> content.text
            isOwn -> stringResource(R.string.preview_own, content.text)
            name != null -> stringResource(R.string.preview_from, name, content.text)
            else -> content.text
        }
    }

private val ChatMessage.SystemEvent.text: String
    @Composable get() {
        val actor = actorName
        val subject = subjectName
        val group = groupName
        return when (kind) {
            ChatMessage.SystemEvent.Kind.MemberAdded -> when {
                subject == null -> stringResource(R.string.event_changed)
                actor == null -> stringResource(R.string.event_joined, subject)
                else -> stringResource(R.string.event_added_by, actor, subject)
            }
            ChatMessage.SystemEvent.Kind.MemberRemoved -> when {
                subject == null -> stringResource(R.string.event_changed)
                actor == null -> stringResource(R.string.event_removed, subject)
                else -> stringResource(R.string.event_removed_by, actor, subject)
            }
            ChatMessage.SystemEvent.Kind.MemberLeft -> (actor ?: subject)
                ?.let { stringResource(R.string.event_left, it) } ?: stringResource(R.string.event_changed)
            ChatMessage.SystemEvent.Kind.GroupRenamed -> group
                ?.let { stringResource(R.string.event_renamed_to, it) } ?: stringResource(R.string.event_renamed)
            ChatMessage.SystemEvent.Kind.Other -> stringResource(R.string.event_changed)
        }
    }

@get:StringRes
val MemberOutcome.Status.text: Int
    get() = when (this) {
        MemberOutcome.Status.Added -> R.string.outcome_added
        MemberOutcome.Status.NotReachable -> R.string.outcome_not_reachable
        MemberOutcome.Status.NeedsAppUpdate -> R.string.outcome_needs_update
        MemberOutcome.Status.NoInboxRelay -> R.string.outcome_no_inbox
        MemberOutcome.Status.LookupIncomplete -> R.string.outcome_incomplete
    }

@get:StringRes
val MemberEntry.Problem.text: Int
    get() = when (this) {
        MemberEntry.Problem.NotAKey -> R.string.error_member_reference
        MemberEntry.Problem.IsYourself -> R.string.entry_yourself
        MemberEntry.Problem.AlreadyListed -> R.string.entry_listed
    }

val VoiceRoomModel.Participant.displayName: String
    @Composable get() =
        if (isOwnAccount) stringResource(R.string.room_own_device) else name ?: stringResource(R.string.room_member)

/** How the link to them is, and once it is connected what they told or show of their sound. */
@get:StringRes
val VoiceRoomModel.Participant.stateText: Int?
    get() = when {
        isConnectingAgain -> R.string.link_connecting_again
        link == null -> null
        link == CallLinkState.Connecting -> R.string.link_connecting
        link == CallLinkState.Failed -> R.string.link_failed
        isDeafened -> R.string.link_deafened
        isMuted -> R.string.link_muted
        else -> R.string.link_connected
    }

@get:StringRes
val VoiceRoomModel.Connection.text: Int
    get() = when (this) {
        VoiceRoomModel.Connection.Alone -> R.string.call_alone
        VoiceRoomModel.Connection.Connecting -> R.string.link_connecting
        VoiceRoomModel.Connection.Connected -> R.string.link_connected
        VoiceRoomModel.Connection.ConnectingAgain -> R.string.link_connecting_again
        VoiceRoomModel.Connection.Incomplete -> R.string.call_incomplete
    }

val CallDevice.text: String
    @Composable get() = name ?: stringResource(when (kind) {
        CallDevice.Kind.Speaker -> R.string.sound_speaker
        CallDevice.Kind.Earpiece -> R.string.sound_earpiece
        CallDevice.Kind.Wired -> R.string.sound_wired
        CallDevice.Kind.Bluetooth -> R.string.sound_bluetooth
    })

/** Null while the sound works. */
@get:StringRes
val CallAudioState.text: Int?
    get() = when (this) {
        CallAudioState.Working -> null
        CallAudioState.OnHold -> R.string.room_on_hold
        CallAudioState.MicrophoneFailed -> R.string.room_microphone_failed
        CallAudioState.MicrophoneTaken -> R.string.room_microphone_taken
    }

@get:StringRes
val AccountSetupState.text: Int
    get() = if (this == AccountSetupState.RecoveryRequired) R.string.setup_failed else R.string.setup_publishing

@get:StringRes
val SignInProgress.StepKind.text: Int
    get() = when (this) {
        SignInProgress.StepKind.Profile -> R.string.step_profile
        SignInProgress.StepKind.Follows -> R.string.step_follows
        SignInProgress.StepKind.Relays -> R.string.step_relays
        SignInProgress.StepKind.InboxRelays -> R.string.step_inbox_relays
        SignInProgress.StepKind.DeviceNotice -> R.string.sign_in_chats
        SignInProgress.StepKind.KeyPackage -> R.string.step_key_package
    }

@get:StringRes
val SignInProgress.Status.text: Int
    get() = when (this) {
        SignInProgress.Status.Pending -> R.string.status_pending
        SignInProgress.Status.Checking -> R.string.status_checking
        SignInProgress.Status.Passed -> R.string.status_passed
        SignInProgress.Status.NeedsInput -> R.string.status_needs_input
        SignInProgress.Status.Failed -> R.string.status_failed
        SignInProgress.Status.Skipped -> R.string.status_skipped
    }

@get:StringRes
val SignInProgress.Problem.text: Int
    get() = when (this) {
        SignInProgress.Problem.Missing -> R.string.problem_missing
        SignInProgress.Problem.Unreachable -> R.string.problem_unreachable
        SignInProgress.Problem.Refused -> R.string.problem_refused
        SignInProgress.Problem.Invalid -> R.string.problem_invalid
        SignInProgress.Problem.Other -> R.string.problem_other
    }

@get:StringRes
val SignInProgress.OtherDevices?.text: Int
    get() = when (this) {
        SignInProgress.OtherDevices.Possible -> R.string.sign_in_others_possible
        SignInProgress.OtherDevices.Unknown -> R.string.sign_in_others_unknown
        SignInProgress.OtherDevices.NoneFound, null -> R.string.sign_in_others_none
    }

@get:StringRes
val SignInProgress.Action.text: Int
    get() = when (this) {
        SignInProgress.Action.Retry -> R.string.action_retry
        SignInProgress.Action.ContinueWithout -> R.string.action_continue_without
        SignInProgress.Action.UseRecommendedRelays -> R.string.action_recommended_relays
        SignInProgress.Action.ContinueAnyway -> R.string.action_continue
    }

fun SignInProgress.Action.command(step: SignInProgress.StepKind): SignInCommand = when (this) {
    SignInProgress.Action.Retry -> SignInCommand.Retry(step)
    SignInProgress.Action.ContinueWithout -> SignInCommand.ContinueWithout(step)
    SignInProgress.Action.UseRecommendedRelays -> SignInCommand.UseRecommendedRelays(step)
    SignInProgress.Action.ContinueAnyway -> SignInCommand.AcknowledgeDeviceNotice
}
