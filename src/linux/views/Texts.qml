pragma Singleton
import QtQuick
import Kannu.Models

// Every text a person reads for a typed value of the view models, as Texts.swift has them on
// the Mac. The models give values; only here do they become words.
QtObject {
    function error(code, detail) {
        switch (code) {
        case Kannu.ErrorCode.StorageBusy:
            return qsTr("Another copy of Kannu is using the same storage. Close it and try again.")
        case Kannu.ErrorCode.InvalidMemberReference:
            return qsTr("That is not a public key. Paste an npub.")
        case Kannu.ErrorCode.InvalidSecretKey:
            return qsTr("That is not a secret key. It starts with nsec1.")
        case Kannu.ErrorCode.AccountAlreadyOnDevice:
            return qsTr("This key is already on this device.")
        case Kannu.ErrorCode.NotReady:
            return qsTr("Kannu is still catching up. Try again in a moment.")
        case Kannu.ErrorCode.MicrophoneUnavailable:
            return qsTr("Kannu found no microphone. Connect one, then join again.")
        case Kannu.ErrorCode.ScreenNotPicked:
            return qsTr("Nothing is shared: no screen or window was chosen.")
        case Kannu.ErrorCode.ScreenUnavailable:
            return qsTr("This desktop does not let Kannu share a screen.")
        case Kannu.ErrorCode.GuestRelaysUnreachable:
            return qsTr("No relay took the guest room's events. Check the connection and try again.")
        case Kannu.ErrorCode.Other:
            return qsTr("Something went wrong: %1").arg(detail)
        }
        return ""
    }

    // isAgain is true for a link that was there before and may come back by itself, isMuted and
    // isDeafened for a connected one whose person is.
    function link(state, isAgain, isMuted, isDeafened) {
        if (isAgain) return qsTr("Connecting again")
        switch (state) {
        case Kannu.LinkState.Connecting:
            return qsTr("Connecting")
        case Kannu.LinkState.Connected:
            return isDeafened ? qsTr("Deafened") : isMuted ? qsTr("Muted") : qsTr("Connected")
        case Kannu.LinkState.Failed:
            return qsTr("Could not connect")
        }
        return ""
    }

    // How the call is, after the kind of its room.
    function call(connection) {
        switch (connection) {
        case Kannu.RoomConnection.Alone:
            return qsTr("nobody else is here yet")
        case Kannu.RoomConnection.Connecting:
            return qsTr("connecting")
        case Kannu.RoomConnection.Connected:
            return qsTr("connected")
        case Kannu.RoomConnection.ConnectingAgain:
            return qsTr("connecting again")
        case Kannu.RoomConnection.Incomplete:
            return qsTr("not connected to everyone")
        }
        return ""
    }

    function shareQuality(quality) {
        switch (quality) {
        case Kannu.ShareQuality.Lighter:
            return qsTr("Lighter: a smaller picture, for a game or a slow computer")
        case Kannu.ShareQuality.Normal:
            return qsTr("Normal")
        case Kannu.ShareQuality.Higher:
            return qsTr("Higher: smoother, and heavier for this computer")
        }
        return ""
    }

    function sharePriority(priority) {
        switch (priority) {
        case Kannu.SharePriority.Movement:
            return qsTr("Smooth movement, for a game or a video")
        case Kannu.SharePriority.Sharpness:
            return qsTr("Sharp text, for a page or code")
        }
        return ""
    }

    function participant(name, isOwnAccount) {
        if (isOwnAccount) return qsTr("You, on another device")
        return name || qsTr("A member")
    }

    // A device in a guest room, by the name it gave.
    function guest(name, isHost) {
        return name || (isHost ? qsTr("A member") : qsTr("A guest"))
    }

    // Who a device saw in a room it is not in: a list of {name, isOwnAccount}.
    function inTheRoom(seen) {
        return qsTr("In the room: %1").arg(listed(names(seen)))
    }
    // The same of the room it is in.
    function inTheRoomWithYou(others) {
        return qsTr("In the room: %1").arg(listed([qsTr("You")].concat(names(others))))
    }
    function names(people) {
        return people.map(each => participant(each.name, each.isOwnAccount))
    }
    function listed(names) {
        return names.length < 2
            ? names.join("")
            : qsTr("%1 and %2").arg(names.slice(0, -1).join(", ")).arg(names[names.length - 1])
    }

    // A microphone or a speaker to pick: {id, name, isMissing}.
    function audioDevice(device) {
        if (device.id === "") return qsTr("System default")
        return device.isMissing ? qsTr("%1 (not connected)").arg(device.name) : device.name
    }

    // What is wrong with the microphone and the speaker of a call: none connected, or the picked
    // one gone or not opening. A line for each, empty while nothing is.
    function replacedDevices(devices) {
        const lines = []
        if (devices.hasNoMicrophone)
            lines.push(qsTr("No microphone is connected, so nobody in a call hears you."))
        else if (devices.missingMicrophone !== "")
            lines.push(qsTr("%1 is not connected. The system's default microphone is used until it is back.").arg(devices.missingMicrophone))
        if (devices.refusedMicrophone !== "")
            lines.push(qsTr("%1 does not open. The system's default microphone is used instead.").arg(devices.refusedMicrophone))
        if (devices.hasNoSpeaker)
            lines.push(qsTr("No speaker is connected, so you hear nobody in a call."))
        else if (devices.missingSpeaker !== "")
            lines.push(qsTr("%1 is not connected. The system's default speaker is used until it is back.").arg(devices.missingSpeaker))
        if (devices.refusedSpeaker !== "")
            lines.push(qsTr("%1 does not open. The system's default speaker is used instead.").arg(devices.refusedSpeaker))
        return lines.join("\n")
    }

    // The push-to-talk key, in the menu that turns it on.
    function talkKey(choices) {
        switch (choices.key) {
        case Kannu.TalkKey.Asking:
            return qsTr("Your desktop asks which key you want to hold.")
        case Kannu.TalkKey.Ready:
            return qsTr("The others hear you while you hold %1.").arg(choices.keyName)
        case Kannu.TalkKey.None:
            return choices.canChooseKey ? qsTr("No key is set.")
                : qsTr("No key is set. Set one for Kannu in your desktop's settings for shortcuts.")
        case Kannu.TalkKey.Unavailable:
            return qsTr("This desktop gives Kannu no key for it.")
        }
        return ""
    }

    // When the others hear this person without push to talk, in the menu that says how.
    function whatIsSent(choices) {
        if (choices.findsSpeech) return qsTr("The others hear you while you speak.")
        return choices.quietest >= 100 ? qsTr("The others hear all that your microphone picks up.")
                                       : qsTr("The others hear what is louder than this.")
    }

    // A member on the map and in the list beside it.
    function onTheMap(name, isOwn) {
        return isOwn ? qsTr("You") : name || qsTr("A member")
    }

    // What the list says of a member's location. age is in seconds, and until is no valid date for
    // a share that runs until the person stops it.
    function sharedLocation(isSharing, hasPosition, isSilent, age, until) {
        if (!isSharing) return qsTr("Does not share")
        const last = hasPosition ? positionAge(age)
                                 : isSilent ? qsTr("No position for a day") : qsTr("No position yet")
        if (isNaN(until)) return last
        const isSoon = until - new Date() < 24 * 3600 * 1000
        return qsTr("%1, until %2").arg(last)
                                   .arg(isSoon ? time(until)
                                               : until.toLocaleString(Qt.locale(),
                                                                      Locale.ShortFormat))
    }
    function positionAge(age) {
        if (age < 60) return qsTr("Just now")
        if (age < 3600) return qsTr("%1 min ago").arg(Math.floor(age / 60))
        return qsTr("%1 h ago").arg(Math.floor(age / 3600))
    }

    // How far a stop came. On a computer it ends a share that the person's phone runs.
    function stoppedShare(stopped) {
        switch (stopped) {
        case Kannu.StoppedShare.Waiting:
            return qsTr("Your phone may not have heard of the stop yet, and may go on sharing until it does. Kannu goes on trying. Your last position can stay readable to the group for up to a day.")
        case Kannu.StoppedShare.NotKept:
            return qsTr("Your phone may not have heard of the stop yet, and this computer could not save it. Leave Kannu open, or stop sharing on your phone.")
        }
        return ""
    }

    function distance(metres) {
        return metres < 1000 ? qsTr("%1 m").arg(metres) : qsTr("%1 km").arg(metres / 1000)
    }

    // Milliseconds in whole tenths of a second.
    function seconds(milliseconds) {
        return qsTr("%1 s").arg((milliseconds / 1000).toLocaleString(Qt.locale(), "f", 1))
    }

    // How far the test of the microphone is, under the button that starts it.
    function microphoneTest(microphone) {
        switch (microphone.test) {
        case Kannu.MicrophoneTest.Starting:
            return qsTr("The microphone is being opened.")
        case Kannu.MicrophoneTest.Waiting:
            return microphone.isSilent
                ? qsTr("Your microphone gives no sound at all. It may be switched off, or it is another one that you want.")
                : qsTr("Say something, then pause to hear it.")
        case Kannu.MicrophoneTest.Keeping:
            return qsTr("Kannu listens until you pause.")
        case Kannu.MicrophoneTest.Playing:
            return qsTr("This is how the others hear you.")
        }
        if (microphone.error === Kannu.ErrorCode.MicrophoneUnavailable)
            return qsTr("Kannu found no microphone. Connect one, then try again.")
        if (microphone.error !== Kannu.ErrorCode.None)
            return error(microphone.error, microphone.errorDetail)
        return qsTr("Hear yourself as the others would. In a room, nobody hears you meanwhile, and you hear nobody.")
    }

    // The keys that mute and deafen, in the menu that turns them on.
    function muteKeys(choices) {
        if (!choices.hasMuteKeys) return qsTr("In Kannu's own window, Ctrl+Shift+M mutes and Ctrl+Shift+D deafens.")
        switch (choices.muteKey) {
        case Kannu.TalkKey.Asking:
            return qsTr("Your desktop asks which keys you want.")
        case Kannu.TalkKey.Unavailable:
            return qsTr("This desktop gives Kannu no keys for them.")
        }
        if (choices.muteKeyName === "" && choices.deafenKeyName === "")
            return choices.canChooseKey ? qsTr("No keys are set.")
                : qsTr("No keys are set. Set them for Kannu in your desktop's settings for shortcuts.")
        const named = name => name === "" ? qsTr("no key") : name
        return qsTr("Mute: %1. Deafen: %2.").arg(named(choices.muteKeyName)).arg(named(choices.deafenKeyName))
    }

    // Why nobody in the room hears this person while push to talk is on.
    function closedMicrophone(choices, isMuted, isDeafened) {
        if (isDeafened) return qsTr("Deafened: you hear nobody, and nobody hears you.")
        switch (choices.key) {
        case Kannu.TalkKey.Asking:
            return qsTr("Your desktop asks which key you want to hold. Nobody hears you before that.")
        case Kannu.TalkKey.Ready:
            return (isMuted ? qsTr("Muted. %1 does nothing until you unmute.")
                            : qsTr("Nobody hears you until you hold %1. The microphone is on."))
                   .arg(choices.keyName)
        case Kannu.TalkKey.None:
            return choices.canChooseKey
                ? qsTr("No key is set for push to talk, so nobody hears you.")
                : qsTr("No key is set for push to talk, so nobody hears you. Set one for Kannu in your desktop's settings for shortcuts.")
        case Kannu.TalkKey.Unavailable:
            return qsTr("This desktop gives Kannu no key for push to talk, so nobody hears you. Turn push to talk off to be heard.")
        }
        return ""
    }

    // The same in a few words.
    function closedMicrophoneInShort(choices, isMuted, isDeafened) {
        if (isDeafened) return qsTr("Deafened")
        if (isMuted) return qsTr("Muted")
        return choices.key === Kannu.TalkKey.Ready ? qsTr("Hold %1 to talk").arg(choices.keyName)
                                                   : qsTr("Nobody hears you")
    }

    function title(kind, name, memberCount) {
        switch (kind) {
        case Kannu.TitleKind.Named:
            return name
        case Kannu.TitleKind.UnnamedGroup:
            return memberCount >= 0 ? qsTr("Group of %n", "", memberCount) : qsTr("Unnamed group")
        }
        return qsTr("Chat unavailable")
    }

    function content(kind, text, systemKind, actor, subject, groupName) {
        switch (kind) {
        case Kannu.ContentKind.Text:
            return text
        case Kannu.ContentKind.Deleted:
            return qsTr("This message was deleted.")
        }
        return systemEvent(systemKind, actor, subject, groupName)
    }

    function systemEvent(kind, actor, subject, groupName) {
        switch (kind) {
        case Kannu.SystemEventKind.MemberAdded:
            if (actor && subject) return qsTr("%1 added %2.").arg(actor).arg(subject)
            if (subject) return qsTr("%1 joined.").arg(subject)
            break
        case Kannu.SystemEventKind.MemberRemoved:
            if (actor && subject) return qsTr("%1 removed %2.").arg(actor).arg(subject)
            if (subject) return qsTr("%1 was removed.").arg(subject)
            break
        case Kannu.SystemEventKind.MemberLeft:
            if (actor || subject) return qsTr("%1 left.").arg(actor || subject)
            break
        case Kannu.SystemEventKind.GroupRenamed:
            return groupName ? qsTr("The group is now called %1.").arg(groupName)
                             : qsTr("The group was renamed.")
        }
        return qsTr("The group changed.")
    }

    function preview(kind, text, systemKind, actor, subject, groupName, senderName, isOwn) {
        const shown = content(kind, text, systemKind, actor, subject, groupName)
        if (kind !== Kannu.ContentKind.Text) return shown
        if (isOwn) return qsTr("You: %1").arg(shown)
        if (senderName) return qsTr("%1: %2").arg(senderName).arg(shown)
        return shown
    }

    function outcome(status) {
        switch (status) {
        case Kannu.OutcomeStatus.Added:
            return qsTr("Added.")
        case Kannu.OutcomeStatus.NotReachable:
            return qsTr("Has not set up Kannu or another Marmot app yet.")
        case Kannu.OutcomeStatus.NeedsAppUpdate:
            return qsTr("Needs to update their app first.")
        case Kannu.OutcomeStatus.NoInboxRelay:
            return qsTr("Has no relay that takes invitations.")
        }
        return qsTr("Could not be looked up right now. Try again.")
    }

    function memberProblem(problem) {
        switch (problem) {
        case Kannu.MemberProblem.NotAKey:
            return qsTr("That is not a public key. Paste an npub.")
        case Kannu.MemberProblem.IsYourself:
            return qsTr("That is your own key.")
        case Kannu.MemberProblem.AlreadyListed:
            return qsTr("That key is already on the list.")
        }
        return ""
    }

    readonly property string signOutDuration: qsTr("This can take a few minutes. Keep Kannu open until it is done.")

    function keyOnClipboard(copiedKey) {
        switch (copiedKey) {
        case Kannu.CopiedKey.ThisAccount:
            return [qsTr("The secret key you copied may be gone once Kannu closes. Paste it somewhere safe first, then copy something else.")]
        case Kannu.CopiedKey.EarlierAccount:
            return [qsTr("The secret key you copied is of an account you signed out of earlier. It may be gone once Kannu closes. Paste it somewhere safe first, then copy something else.")]
        }
        return []
    }

    function signingOut(closesAfter, canClose, copiedKey) {
        const said = [closesAfter && copiedKey === Kannu.CopiedKey.None
            ? qsTr("This can take a few minutes. Kannu closes by itself once it is done.")
            : signOutDuration]
        if (closesAfter || canClose) said.push(...keyOnClipboard(copiedKey))
        if (canClose)
            said.push(qsTr("If you close Kannu now, your key and your messages may still be on this device. The next time Kannu starts, it asks to finish signing out."))
        return said
    }

    // What signing out could not do and what the person can do about it, a few sentences for each.
    // folder is where Kannu keeps its data.
    function signOutLeft(notice, folder) {
        const left = []
        if (notice.groupsNotLeft === 1)
            left.push(qsTr("1 chat still lists you as a member. You are its only admin, or Kannu could not reach it in time. Without an admin nobody can invite or remove people there."))
        else if (notice.groupsNotLeft > 1)
            left.push(qsTr("%1 chats still list you as a member. You are their only admin, or Kannu could not reach them in time. Without an admin nobody can invite or remove people there.").arg(notice.groupsNotLeft))
        if (notice.groupsOfOtherDevice === 1)
            left.push(qsTr("1 chat still lists you as a member, because another device of yours is in it."))
        else if (notice.groupsOfOtherDevice > 1)
            left.push(qsTr("%1 chats still list you as a member, because another device of yours is in them.").arg(notice.groupsOfOtherDevice))
        if (notice.isInterrupted)
            left.push(qsTr("Signing out was cut short, so Kannu does not know whether you left every chat. Some may still list you as a member."))
        else if (notice.areGroupsUnsure)
            left.push(qsTr("Kannu does not know whether every chat heard that you left. Some may still list you as a member."))
        if (notice.isSharingUntold)
            left.push(qsTr("Not every chat may know yet that you no longer share your location. Your last position can stay readable to the group for up to a day."))
        if (notice.isKeyPackageLeft)
            left.push(qsTr("A relay may still offer your key for invitations to this device. People can go on inviting you, but this device no longer receives it."))
        if (notice.areDevicesNotReached)
            left.push(qsTr("Kannu could not reach your other devices in time. They may go on listing this one."))
        if (!notice.isRemoved)
            left.push(qsTr("Some of your data may still be on this computer. Kannu tries to delete it each time it starts. To delete it yourself, close Kannu and delete the folder %1. Your key may still be in the system's password store, under app.kannu.").arg(folder))
        return left
    }

    function setup(state) {
        if (state === Kannu.SetupState.RecoveryRequired)
            return qsTr("Kannu could not publish your account to the relays. Check the connection and restart Kannu.")
        return qsTr("Publishing your account to the relays. Others can invite you once this is done.")
    }

    function step(kind) {
        switch (kind) {
        case Kannu.SignInStep.Profile:
            return qsTr("Profile")
        case Kannu.SignInStep.Follows:
            return qsTr("Follow list")
        case Kannu.SignInStep.Relays:
            return qsTr("Relays")
        case Kannu.SignInStep.InboxRelays:
            return qsTr("Inbox relays")
        case Kannu.SignInStep.DeviceNotice:
            return qsTr("Chats on this device")
        }
        return qsTr("Key for invitations")
    }

    function status(value) {
        switch (value) {
        case Kannu.SignInStatus.Pending:
            return qsTr("Waiting")
        case Kannu.SignInStatus.Checking:
            return qsTr("Checking")
        case Kannu.SignInStatus.Passed:
            return qsTr("Done")
        case Kannu.SignInStatus.NeedsInput:
            return qsTr("Needs your answer")
        case Kannu.SignInStatus.Failed:
            return qsTr("Failed")
        }
        return qsTr("Skipped")
    }

    function signInProblem(problem) {
        switch (problem) {
        case Kannu.SignInProblem.Missing:
            return qsTr("Nothing was found on the relays.")
        case Kannu.SignInProblem.Unreachable:
            return qsTr("A relay did not answer.")
        case Kannu.SignInProblem.Refused:
            return qsTr("A relay refused.")
        case Kannu.SignInProblem.Invalid:
            return qsTr("What was found cannot be used.")
        }
        return qsTr("The check did not finish.")
    }

    function action(value) {
        switch (value) {
        case Kannu.SignInAction.Retry:
            return qsTr("Try again")
        case Kannu.SignInAction.ContinueWithout:
            return qsTr("Continue without")
        case Kannu.SignInAction.UseRecommendedRelays:
            return qsTr("Use Kannu's relays")
        }
        return qsTr("Continue")
    }

    function otherDevices(found) {
        switch (found) {
        case Kannu.OtherDevices.Possible:
            return qsTr("Other sign-in records were found. They may belong to another installation or an earlier one.")
        case Kannu.OtherDevices.Unknown:
            return qsTr("Other sign-ins could not be checked.")
        }
        return qsTr("No other sign-in records were found on the relays that answered.")
    }

    function delivery(value) {
        switch (value) {
        case Kannu.Delivery.Pending:
            return qsTr("Sending")
        case Kannu.Delivery.Sent:
            return qsTr("Sent")
        case Kannu.Delivery.Failed:
        case Kannu.Delivery.Lost:
            return qsTr("Not sent")
        }
        return ""
    }

    function time(date) {
        return date.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
    }

    // The whole date, for the line above a day's first message.
    function date(date) {
        return date.toLocaleDateString(Qt.locale(), Locale.LongFormat)
    }

    // A time today, Yesterday, or else the date, for the chat list.
    function day(date) {
        const today = new Date()
        today.setHours(0, 0, 0, 0)
        if (date >= today) return time(date)
        const yesterday = new Date(today)
        yesterday.setDate(today.getDate() - 1)
        if (date >= yesterday) return qsTr("Yesterday")
        return date.toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }
}
