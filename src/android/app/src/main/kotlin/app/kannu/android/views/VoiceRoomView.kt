package app.kannu.android.views

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.annotation.DrawableRes
import androidx.annotation.StringRes
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.FilledIconButton
import androidx.compose.material3.FilledTonalIconButton
import androidx.compose.material3.FilledTonalIconToggleButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButtonDefaults
import androidx.compose.material3.LocalContentColor
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.RadioButton
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberSliderState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.luminance
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.core.content.edit
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LifecycleEventEffect
import app.kannu.android.R
import app.kannu.android.VoiceRoomService
import app.kannu.core.calls.CallChoices
import app.kannu.core.calls.CallLinkState
import app.kannu.core.calls.CallPeer
import app.kannu.core.client.KannuError
import app.kannu.core.viewmodels.ConversationModel
import app.kannu.core.viewmodels.VoiceRoomModel
import kotlin.math.roundToInt

/** The group's voice room, above its messages. */
@Composable
fun VoiceRoomBar(voiceRoom: VoiceRoomModel, chat: ConversationModel) {
    val isHere = voiceRoom.joinedGroupId == chat.groupId
    Surface(color = MaterialTheme.colorScheme.surfaceContainer) {
        Column(
            Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp),
            verticalArrangement = Arrangement.spacedBy(4.dp),
        ) {
            FlowRow(itemVerticalAlignment = Alignment.CenterVertically) {
                Row(
                    Modifier.weight(1f), horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    RoomSymbol(isHere && voiceRoom.isSpeaking)
                    Text(
                        stringResource(R.string.room), Modifier.semantics { heading() },
                        style = MaterialTheme.typography.titleSmall)
                }
                Row(
                    horizontalArrangement = Arrangement.spacedBy(4.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    MuteButton(voiceRoom)
                    DeafenButton(voiceRoom)
                    if (isHere) {
                        SoundSettingsButton(voiceRoom)
                        LeaveButton(voiceRoom)
                    } else {
                        Button(
                            rememberJoin(voiceRoom, chat), enabled = !voiceRoom.isJoining && chat.canJoinRoom,
                        ) {
                            Text(stringResource(R.string.room_join))
                        }
                    }
                }
            }
            if (isHere) {
                voiceRoom.audioState.text?.let { AudioTrouble(stringResource(it)) }
                Participants(voiceRoom)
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
            RoomSymbol(voiceRoom.isSpeaking, label = stringResource(R.string.room))
            Column(Modifier.weight(1f)) {
                Text(
                    title ?: stringResource(R.string.room), maxLines = 1, overflow = TextOverflow.Ellipsis,
                    style = MaterialTheme.typography.titleSmall)
                Footnote(stringResource(voiceRoom.connection.text))
            }
            Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                MuteButton(voiceRoom)
                DeafenButton(voiceRoom)
                LeaveButton(voiceRoom)
            }
        }
    }

/** The room's symbol, on a disc while the person at this device speaks and the others hear it. */
@Composable
private fun RoomSymbol(isSpeaking: Boolean, label: String? = null) = Box(
    Modifier.size(32.dp).then(if (isSpeaking) Modifier.background(speakingColor, CircleShape) else Modifier),
    contentAlignment = Alignment.Center,
) {
    Icon(
        painterResource(R.drawable.ic_graphic_eq), if (isSpeaking) stringResource(R.string.room_you_speak) else label,
        tint = if (isSpeaking) MaterialTheme.colorScheme.surface else LocalContentColor.current)
}

private val speakingColor: Color
    @Composable get() =
        if (MaterialTheme.colorScheme.surface.luminance() > 0.5f) Color(0xFF1B7F43) else Color(0xFF2ECC71)

/** Closed by deafening too, so that opening it ends both. */
@Composable
private fun MuteButton(voiceRoom: VoiceRoomModel) {
    val isClosed = voiceRoom.isMuted || voiceRoom.isDeafened
    CallToggle(
        isClosed, voiceRoom::setMuted, if (isClosed) R.drawable.ic_mic_off else R.drawable.ic_mic, R.string.room_mute)
}

@Composable
private fun DeafenButton(voiceRoom: VoiceRoomModel) = CallToggle(
    voiceRoom.isDeafened, voiceRoom::setDeafened,
    if (voiceRoom.isDeafened) R.drawable.ic_headset_off else R.drawable.ic_headset, R.string.room_deafen)

/** TalkBack reads the label with the button's state, so the label stays the same. */
@Composable
private fun CallToggle(
    isOn: Boolean, onSwitch: (Boolean) -> Unit, @DrawableRes icon: Int, @StringRes label: Int,
) = FilledTonalIconToggleButton(
    isOn, onSwitch, Modifier.size(48.dp),
    colors = IconButtonDefaults.filledTonalIconToggleButtonColors(
        checkedContainerColor = MaterialTheme.colorScheme.errorContainer,
        checkedContentColor = MaterialTheme.colorScheme.onErrorContainer),
) { Symbol(icon, label = stringResource(label)) }

@Composable
private fun LeaveButton(voiceRoom: VoiceRoomModel) {
    val command = rememberCommands()
    FilledIconButton(
        { command { voiceRoom.leave() } }, Modifier.size(48.dp),
        colors = IconButtonDefaults.filledIconButtonColors(
            MaterialTheme.colorScheme.error, MaterialTheme.colorScheme.onError),
    ) { Symbol(R.drawable.ic_call_end, label = stringResource(R.string.room_leave)) }
}

@Composable
private fun SoundSettingsButton(voiceRoom: VoiceRoomModel) {
    var isOpen by remember { mutableStateOf(false) }
    FilledTonalIconButton({ isOpen = true }, Modifier.size(48.dp)) {
        Symbol(R.drawable.ic_tune, label = stringResource(R.string.sound_settings))
    }
    if (isOpen) SoundSettings(voiceRoom) { isOpen = false }
}

/** What the call goes over, and whether the device plays a sound when people come and go. */
@Composable
fun SoundSettings(voiceRoom: VoiceRoomModel, onDismiss: () -> Unit) {
    val command = rememberCommands()
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.sound_settings)) },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState())) {
                val devices = voiceRoom.devices
                if (devices.all.isNotEmpty()) Column(Modifier.selectableGroup()) {
                    Text(stringResource(R.string.sound_device), Modifier.semantics { heading() })
                    devices.all.forEach { device ->
                        val isCurrent = device.id == devices.current?.id
                        ChoiceRow(Modifier.selectable(isCurrent, role = Role.RadioButton) {
                            command { voiceRoom.pick(device) }
                        }) {
                            RadioButton(isCurrent, onClick = null)
                            Text(device.text, Modifier.weight(1f))
                        }
                    }
                }
                ChoiceRow(
                    Modifier.toggleable(voiceRoom.hasChimes, role = Role.Switch, onValueChange = voiceRoom::setChimes),
                ) {
                    Text(stringResource(R.string.sound_chimes), Modifier.weight(1f))
                    Switch(voiceRoom.hasChimes, onCheckedChange = null)
                }
            }
        },
        confirmButton = { TextButton(onDismiss) { Text(stringResource(R.string.ok)) } },
    )
}

@Composable
private fun ChoiceRow(modifier: Modifier, content: @Composable RowScope.() -> Unit) = Row(
    modifier.fillMaxWidth().heightIn(min = 48.dp), horizontalArrangement = Arrangement.spacedBy(12.dp),
    verticalAlignment = Alignment.CenterVertically, content = content)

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
private fun Participants(voiceRoom: VoiceRoomModel) {
    val participants = voiceRoom.participants
    val context = LocalContext.current
    var mayReachLocalNetwork by remember { mutableStateOf(context.mayReachLocalNetwork) }
    LifecycleEventEffect(Lifecycle.Event.ON_RESUME) { mayReachLocalNetwork = context.mayReachLocalNetwork }
    val areAllLinked = participants.isNotEmpty() && participants.all { it.link == CallLinkState.Connected }
    var picked: CallPeer? by remember { mutableStateOf(null) }
    // A full room must leave the messages their place, and half a row shows that there are more.
    Column(Modifier.heightIn(max = 168.dp).verticalScroll(rememberScrollState())) {
        if (participants.isEmpty()) Footnote(stringResource(R.string.room_empty))
        participants.forEach { participant ->
            key(participant.id) { ParticipantRow(participant) { picked = participant.id } }
        }
        if (!mayReachLocalNetwork && !areAllLinked) LocalNetworkNotice()
    }
    participants.firstOrNull { it.id == picked }?.let { VolumeDialog(voiceRoom, it) { picked = null } }
}

/** A person in the room this device is in. A tap opens how loud they are heard here. */
@Composable
private fun ParticipantRow(participant: VoiceRoomModel.Participant, onVolume: () -> Unit) = Row(
    Modifier.fillMaxWidth()
        .clickable(onClickLabel = stringResource(R.string.volume_change), role = Role.Button, onClick = onVolume)
        .heightIn(min = 48.dp),
    horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically,
) {
    Person(participant.displayName, participant.isSpeaking, Modifier.weight(1f), MaterialTheme.typography.bodyMedium)
    if (participant.screen != null) {
        Symbol(R.drawable.ic_screen_share, Modifier.size(16.dp), stringResource(R.string.room_sharing))
    }
    ParticipantState(participant)
    if (participant.volume != CallChoices.NORMAL_VOLUME) {
        Footnote(stringResource(R.string.volume_percent, participant.volume))
    }
    Icon(
        painterResource(when {
            participant.volume == 0 -> R.drawable.ic_volume_off
            participant.volume < CallChoices.NORMAL_VOLUME -> R.drawable.ic_volume_down
            else -> R.drawable.ic_volume_up
        }),
        contentDescription = null, Modifier.size(20.dp), tint = MaterialTheme.colorScheme.onSurfaceVariant)
}

/** A name with a mark while they speak, which keeps its place so that nothing beside it moves. */
@Composable
private fun Person(name: String, isSpeaking: Boolean, modifier: Modifier, style: TextStyle) = Row(
    modifier, horizontalArrangement = Arrangement.spacedBy(4.dp), verticalAlignment = Alignment.CenterVertically,
) {
    Text(name, Modifier.weight(1f, fill = false), style = style)
    Icon(
        painterResource(R.drawable.ic_graphic_eq),
        contentDescription = if (isSpeaking) stringResource(R.string.room_speaking) else null,
        Modifier.size(16.dp).alpha(if (isSpeaking) 1f else 0f), tint = speakingColor)
}

@Composable
private fun ParticipantState(participant: VoiceRoomModel.Participant) {
    val text = participant.stateText ?: return
    val color = if (text == R.string.link_failed) MaterialTheme.colorScheme.error
    else MaterialTheme.colorScheme.onSurfaceVariant
    val icon = when (text) {
        R.string.link_connected -> R.drawable.ic_check
        R.string.link_failed -> R.drawable.ic_error
        R.string.link_muted -> R.drawable.ic_mic_off
        R.string.link_deafened -> R.drawable.ic_headset_off
        else -> R.drawable.ic_sync
    }
    Icon(painterResource(icon), contentDescription = null, Modifier.size(16.dp), tint = color)
    Text(stringResource(text), color = color, style = MaterialTheme.typography.bodySmall)
}

/** How loud this device plays one person, for all their devices and in every room. */
@Composable
fun VolumeDialog(voiceRoom: VoiceRoomModel, participant: VoiceRoomModel.Participant, onDismiss: () -> Unit) {
    val title = stringResource(R.string.volume_of, participant.displayName)
    val percent = stringResource(R.string.volume_percent, participant.volume)
    fun set(volume: Int) = voiceRoom.setVolume(participant.id.accountId, volume)
    val slider = rememberSliderState(
        participant.volume.toFloat(), steps = CallChoices.MAX_VOLUME / 5 - 1,
        trackRange = 0f..CallChoices.MAX_VOLUME.toFloat())
    // The button and the account's other row change the volume too.
    SideEffect { slider.value = participant.volume.toFloat() }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(title) },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState())) {
                Text(percent, Modifier.clearAndSetSemantics {})
                Slider(
                    slider, { set(it.roundToInt()) },
                    Modifier.semantics {
                        contentDescription = title
                        stateDescription = percent
                    },
                    // Of 39 steps the marks would be a line of their own.
                    colors = SliderDefaults.colors(
                        activeTickColor = Color.Transparent, inactiveTickColor = Color.Transparent))
                Footnote(stringResource(R.string.volume_yours))
            }
        },
        confirmButton = { TextButton(onDismiss) { Text(stringResource(R.string.ok)) } },
        dismissButton = {
            TextButton(
                { set(CallChoices.NORMAL_VOLUME) }, enabled = participant.volume != CallChoices.NORMAL_VOLUME,
            ) { Text(stringResource(R.string.volume_normal)) }
        },
    )
}

/**
 * Who is in a group's voice room, a line each. In the room this device is in with the person first
 * and what each does there, and in any other the names alone, since nothing tells the rest.
 */
@Composable
fun RoomPeople(voiceRoom: VoiceRoomModel, groupId: String) {
    val isHere = voiceRoom.joinedGroupId == groupId
    val people = (if (isHere) voiceRoom.participants else voiceRoom.seen[groupId]).orEmpty()
    if (!isHere && people.isEmpty()) return
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        Icon(
            painterResource(R.drawable.ic_graphic_eq), stringResource(R.string.room),
            Modifier.padding(top = 2.dp).size(16.dp), tint = MaterialTheme.colorScheme.onSurfaceVariant)
        Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
            if (isHere) SeenPerson(
                stringResource(R.string.room_you), voiceRoom.isSpeaking, voiceRoom.isMuted, voiceRoom.isDeafened)
            people.forEach { SeenPerson(it.displayName, it.isSpeaking, it.isMuted, it.isDeafened) }
        }
    }
}

@Composable
private fun SeenPerson(name: String, isSpeaking: Boolean, isMuted: Boolean, isDeafened: Boolean) = Row(
    horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically,
) {
    Person(name, isSpeaking, Modifier.weight(1f, fill = false), MaterialTheme.typography.bodySmall)
    if (isDeafened) Footnote(stringResource(R.string.link_deafened))
    else if (isMuted) Footnote(stringResource(R.string.link_muted))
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
