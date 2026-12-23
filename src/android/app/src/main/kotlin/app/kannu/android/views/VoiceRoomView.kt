package app.kannu.android.views

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.FilledTonalIconToggleButton
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.core.content.edit
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LifecycleEventEffect
import app.kannu.android.R
import app.kannu.android.VoiceRoomService
import app.kannu.core.calls.CallLinkState
import app.kannu.core.client.KannuError
import app.kannu.core.viewmodels.ConversationModel
import app.kannu.core.viewmodels.VoiceRoomModel

/** The group's voice room, above its messages. */
@Composable
fun VoiceRoomBar(voiceRoom: VoiceRoomModel, chat: ConversationModel) {
    val isHere = voiceRoom.joinedGroupId == chat.groupId
    Surface(color = MaterialTheme.colorScheme.surfaceContainer) {
        Column(
            Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp),
            verticalArrangement = Arrangement.spacedBy(4.dp),
        ) {
            Row(
                horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically,
            ) {
                Symbol(R.drawable.ic_graphic_eq)
                Text(
                    stringResource(R.string.room), Modifier.weight(1f).semantics { heading() },
                    style = MaterialTheme.typography.titleSmall)
                if (isHere) VoiceRoomControls(voiceRoom) else {
                    Button(
                        rememberJoin(voiceRoom, chat), enabled = !voiceRoom.isJoining && chat.canJoinRoom,
                    ) {
                        Text(stringResource(R.string.room_join))
                    }
                }
            }
            if (isHere) {
                voiceRoom.audioState.text?.let { AudioTrouble(stringResource(it)) }
                Participants(voiceRoom.participants)
            } else {
                voiceRoom.seen[chat.groupId]?.let { seen ->
                    Footnote(stringResource(R.string.room_seen, seen.map { it.displayName }.joinToString()))
                }
                if (voiceRoom.joinedGroupId != null) Footnote(stringResource(R.string.room_switch))
            }
        }
    }
}

/** The room the device is in, below the chat list. */
@Composable
fun JoinedRoomBar(voiceRoom: VoiceRoomModel, title: String?, onOpen: () -> Unit) =
    Surface(color = MaterialTheme.colorScheme.surfaceContainer) {
        Row(
            Modifier.fillMaxWidth().clickable(onClick = onOpen).navigationBarsPadding()
                .padding(horizontal = 16.dp, vertical = 8.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically,
        ) {
            Symbol(R.drawable.ic_graphic_eq, label = stringResource(R.string.room))
            Text(
                title ?: stringResource(R.string.room), Modifier.weight(1f), maxLines = 1,
                overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.titleSmall)
            VoiceRoomControls(voiceRoom)
        }
    }

@Composable
private fun VoiceRoomControls(voiceRoom: VoiceRoomModel) {
    val command = rememberCommands()
    FilledTonalIconToggleButton(
        voiceRoom.isMuted, { isMuted -> command { voiceRoom.setMuted(isMuted) } }, Modifier.size(48.dp),
    ) {
        // TalkBack reads the label with the button's state, so the label stays the same.
        Symbol(
            if (voiceRoom.isMuted) R.drawable.ic_mic_off else R.drawable.ic_mic,
            label = stringResource(R.string.room_mute))
    }
    OutlinedButton({ command { voiceRoom.leave() } }) { Text(stringResource(R.string.room_leave)) }
}

@Composable
private fun AudioTrouble(text: String) = Row(
    Modifier.fillMaxWidth().semantics(mergeDescendants = true) { liveRegion = LiveRegionMode.Polite },
    horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically,
) {
    Icon(
        painterResource(R.drawable.ic_error), contentDescription = null, Modifier.size(16.dp),
        tint = MaterialTheme.colorScheme.error)
    Text(text, color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall)
}

@Composable
private fun Participants(participants: List<VoiceRoomModel.Participant>) {
    val context = LocalContext.current
    var mayReachLocalNetwork by remember { mutableStateOf(context.mayReachLocalNetwork) }
    LifecycleEventEffect(Lifecycle.Event.ON_RESUME) { mayReachLocalNetwork = context.mayReachLocalNetwork }
    val areAllLinked = participants.isNotEmpty() && participants.all { it.link == CallLinkState.Connected }
    val hasNotice = !mayReachLocalNetwork && !areAllLinked
    // A full room must leave the messages their place.
    Column(
        Modifier.heightIn(max = 160.dp)
            .then(if (hasNotice) Modifier.verticalScroll(rememberScrollState()) else Modifier.scrolling()),
        verticalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        if (participants.isEmpty()) Footnote(stringResource(R.string.room_empty))
        participants.forEach { participant ->
            Row(
                Modifier.fillMaxWidth().semantics(mergeDescendants = true) {},
                horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically,
            ) {
                Text(participant.displayName, Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
                if (participant.screen != null) {
                    Symbol(R.drawable.ic_screen_share, Modifier.size(16.dp), stringResource(R.string.room_sharing))
                }
                participant.link?.let { LinkState(it) }
            }
        }
        if (hasNotice) LocalNetworkNotice()
    }
}

@Composable
private fun LinkState(state: CallLinkState) {
    val color = if (state == CallLinkState.Failed) MaterialTheme.colorScheme.error
    else MaterialTheme.colorScheme.onSurfaceVariant
    val icon = when (state) {
        CallLinkState.Connecting -> R.drawable.ic_sync
        CallLinkState.Connected -> R.drawable.ic_check
        CallLinkState.Failed -> R.drawable.ic_error
    }
    Icon(painterResource(icon), contentDescription = null, Modifier.size(16.dp), tint = color)
    Text(stringResource(state.text), color = color, style = MaterialTheme.typography.bodySmall)
}

/** Where Android keeps Kannu from the local network, what that costs and where to change it. */
@Composable
private fun LocalNetworkNotice() {
    val context = LocalContext.current
    ButtonRow {
        Footnote(stringResource(R.string.room_local_network_refused))
        TextButton(context::openAppSettings) { Text(stringResource(R.string.open_settings)) }
    }
}

@Composable
fun LocalNetworkReason(onContinue: () -> Unit, onSkip: () -> Unit, onDismiss: () -> Unit) = AlertDialog(
    onDismissRequest = onDismiss,
    title = { Text(stringResource(R.string.room_local_network_title)) },
    text = { DialogText(stringResource(R.string.room_local_network_reason)) },
    confirmButton = { TextButton(onContinue) { Text(stringResource(R.string.action_continue)) } },
    dismissButton = { TextButton(onSkip) { Text(stringResource(R.string.room_local_network_skip)) } },
)

/**
 * Joins the room, and before the first join asks for the microphone, for the notification that
 * shows it is on, and for the local network. Only the microphone is needed.
 */
@Composable
private fun rememberJoin(voiceRoom: VoiceRoomModel, chat: ConversationModel): () -> Unit {
    val context = LocalContext.current.applicationContext
    val command = rememberCommands()
    fun join() = command {
        // The chat may have closed while Android asked its question.
        if (chat.canJoinRoom) {
            VoiceRoomService.start(context)
            voiceRoom.join(chat.groupId)
        }
    }
    val request = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        if (context.mayRecord) join() else voiceRoom.error = KannuError.MicrophoneDenied
    }
    val asked = remember { context.getSharedPreferences("asked", Context.MODE_PRIVATE) }
    var isExplaining by remember { mutableStateOf(false) }
    fun answer() {
        isExplaining = false
        asked.edit { putBoolean(Manifest.permission.ACCESS_LOCAL_NETWORK, true) }
    }
    if (isExplaining) LocalNetworkReason(
        onContinue = {
            answer()
            request.launch(permissions + Manifest.permission.ACCESS_LOCAL_NETWORK)
        },
        onSkip = {
            answer()
            if (context.mayRecord) join() else request.launch(permissions)
        },
        onDismiss = { isExplaining = false })
    return {
        val wasAsked = asked.getBoolean(Manifest.permission.ACCESS_LOCAL_NETWORK, false)
        when {
            !context.mayReachLocalNetwork && !wasAsked -> isExplaining = true
            context.mayRecord -> join()
            else -> request.launch(permissions)
        }
    }
}

private val permissions = buildList {
    add(Manifest.permission.RECORD_AUDIO)
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) add(Manifest.permission.POST_NOTIFICATIONS)
}.toTypedArray()

/** Android leaves the local network open below version 17. */
private val Context.mayReachLocalNetwork: Boolean
    get() = Build.VERSION.SDK_INT < Build.VERSION_CODES.CINNAMON_BUN ||
        checkSelfPermission(Manifest.permission.ACCESS_LOCAL_NETWORK) == PackageManager.PERMISSION_GRANTED

private val Context.mayRecord: Boolean
    get() = checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED
