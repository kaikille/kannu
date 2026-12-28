package app.kannu.android.views

import android.text.format.DateFormat
import androidx.compose.foundation.LocalIndication
import androidx.compose.foundation.clickable
import androidx.compose.foundation.focusable
import androidx.compose.foundation.indication
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.consumeWindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.material3.Badge
import androidx.compose.material3.BadgedBox
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.FilledIconButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.minimumInteractiveComponentSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusDirection
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.isShiftPressed
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onKeyEvent
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.layout.Layout
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LifecycleEventEffect
import app.kannu.android.R
import app.kannu.core.client.ChatService
import app.kannu.core.models.ChatMessage
import app.kannu.core.models.Conversation
import app.kannu.core.viewmodels.ConversationModel
import app.kannu.core.viewmodels.LocationMapModel
import app.kannu.core.viewmodels.LocationSharesModel
import app.kannu.core.viewmodels.VoiceRoomModel
import java.util.Date
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch

private enum class Sheet { Invite, Members, Map }

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun ConversationView(
    model: ConversationModel, service: ChatService, voiceRoom: VoiceRoomModel, locations: LocationSharesModel,
    isConnectionLost: Boolean, onClose: () -> Unit,
) {
    var sheet: Sheet? by rememberSaveable { mutableStateOf(null) }
    val command = rememberCommands()
    LaunchedEffect(model) { model.observe() }
    LifecycleEventEffect(Lifecycle.Event.ON_STOP) { command { model.leave() } }
    DisposableEffect(model) { onDispose { command { model.leave() } } }
    val isHere = voiceRoom.joinedGroupId == model.groupId
    val sharer = voiceRoom.shownSharer.takeIf { isHere }
    if (sharer != null && voiceRoom.isScreenFull) FullScreen(voiceRoom, sharer) { voiceRoom.isScreenFull = false }
    // A picture that comes back after a gap fills the display only while the chat stayed open.
    DisposableEffect(voiceRoom) { onDispose { voiceRoom.isScreenFull = false } }
    val messages = remember { FocusRequester() }
    val composer = remember { FocusRequester() }

    when (sheet) {
        Sheet.Invite -> InviteView(model.account, model.groupId, service) { sheet = null }
        Sheet.Members -> MembersView(model.account, model.groupId, service) { sheet = null }
        Sheet.Map -> LocationMapView(
            remember { LocationMapModel(model.account, model.groupId, service, locations) },
            model.conversation?.title?.text.orEmpty(), model.canJoinRoom) { sheet = null }
        null -> Scaffold(
            topBar = {
                TopAppBar(
                    title = {
                        Text(
                            model.conversation?.title?.text.orEmpty(), maxLines = 1,
                            overflow = TextOverflow.Ellipsis)
                    },
                    navigationIcon = {
                        IconButton(onClose) {
                            Symbol(R.drawable.ic_arrow_back, label = stringResource(R.string.back))
                        }
                    },
                    actions = {
                        MapButton(locations.counts[model.groupId] ?: 0) { sheet = Sheet.Map }
                        IconButton({ sheet = Sheet.Members }) {
                            Symbol(R.drawable.ic_group, label = stringResource(R.string.members))
                        }
                        IconButton(
                            { sheet = Sheet.Invite }, enabled = model.conversation?.canInvite == true,
                        ) { Symbol(R.drawable.ic_person_add, label = stringResource(R.string.invite)) }
                    },
                )
            },
        ) { padding ->
            RoomLayout(
                isHere, isWindowLowAndWide(),
                Modifier.fillMaxSize().padding(padding).consumeWindowInsets(padding).imePadding(),
                bar = {
                    Column {
                        if (isConnectionLost) StatusRow(R.drawable.ic_error, stringResource(R.string.no_relay))
                        VoiceRoomBar(voiceRoom, model)
                    }
                },
                screen = {
                    if (sharer != null && !voiceRoom.isScreenFull) {
                        SharedScreen(voiceRoom, sharer) { voiceRoom.isScreenFull = true }
                    }
                },
                messages = {
                    Box { model.conversation?.let { Messages(it, model, messages, composer) } ?: Loading() }
                },
                field = {
                    Composer(model, Modifier.focusRequester(composer).focusProperties {
                        if (model.conversation?.messages?.isNotEmpty() == true) previous = messages
                    })
                })
        }
    }
}

/** Opens the map, with how many share there while anyone does. */
@Composable
private fun MapButton(count: Int, onOpen: () -> Unit) {
    val label = if (count == 0) stringResource(R.string.map) else pluralStringResource(R.plurals.map_sharing, count, count)
    // Around the button, whose round edge would cut off a number in a large font.
    BadgedBox(
        badge = {
            if (count > 0) Badge(
                Modifier.offset((-12).dp, 12.dp).clearAndSetSemantics {},
                containerColor = MaterialTheme.colorScheme.primary, contentColor = MaterialTheme.colorScheme.onPrimary,
            ) { Text("%d".format(count)) }
        },
    ) { IconButton(onOpen) { Symbol(R.drawable.ic_map, label = label) } }
}

/** A phone on its side, where the room goes beside the messages. */
@Composable
private fun isWindowLowAndWide() = with(LocalWindowInfo.current.containerDpSize) { height < 480.dp && width >= 600.dp }

/**
 * The parts below each other, or in a low window the room's two beside the chat's two. One layout places
 * them both ways, since a part that moved to another would lose the field's focus and the place in the
 * messages.
 */
@Composable
private fun RoomLayout(
    isHere: Boolean, isLowAndWide: Boolean, modifier: Modifier, bar: @Composable () -> Unit,
    screen: @Composable () -> Unit, messages: @Composable () -> Unit, field: @Composable () -> Unit,
) = Layout(listOf(bar, screen, messages, field), modifier) { (bar, screen, messages, field), constraints ->
    val width = constraints.maxWidth
    val height = constraints.maxHeight
    // Over an open keyboard there is no room for the bar above the field, in the voice room or not.
    val isBeside = isLowAndWide && (isHere || height < 160.dp.roundToPx())
    val roomWidth = if (isBeside) width / 2 else width
    val chatWidth = if (isBeside) width - roomWidth else width
    // Measured first, so that it keeps its height in a low window.
    val fieldPart = field.single().measure(Constraints(chatWidth, chatWidth, maxHeight = height))
    val roomHeight = if (isBeside) height else height - fieldPart.height
    val barPart = bar.single().measure(Constraints(roomWidth, roomWidth, maxHeight = roomHeight))
    val rest = roomHeight - barPart.height
    val screenHeight = (if (isBeside) rest else minOf(roomWidth * 9 / 16, 360.dp.roundToPx(), rest / 2))
        .takeIf { it >= 48.dp.roundToPx() } ?: 0
    val screenPart = screen.singleOrNull()?.measure(Constraints.fixed(roomWidth, screenHeight))
    val messagesTop = if (isBeside) 0 else barPart.height + (screenPart?.height ?: 0)
    val messagesPart = messages.single()
        .measure(Constraints.fixed(chatWidth, height - fieldPart.height - messagesTop))
    layout(width, height) {
        barPart.placeRelative(0, 0)
        if (screenHeight > 0) screenPart?.placeRelative(0, barPart.height)
        messagesPart.placeRelative(width - chatWidth, messagesTop)
        fieldPart.placeRelative(width - chatWidth, height - fieldPart.height)
    }
}

/**
 * The newest message is the list's first item and lies at the bottom. Each text takes the focus for
 * its selection, so the list itself is the keyboard's one stop, and the next is the composer.
 */
@Composable
private fun Messages(
    conversation: Conversation, model: ConversationModel, focus: FocusRequester, composer: FocusRequester,
) {
    val state = rememberLazyListState()
    val interactions = remember { MutableInteractionSource() }
    val newest = conversation.messages.lastOrNull()
    LaunchedEffect(newest?.id) {
        if (newest == null) return@LaunchedEffect
        // The list keeps the message that was at the bottom in place, so a new one needs a scroll,
        // but not while someone reads further up. A finger on the list cancels the scroll, which must
        // not end this effect before the message counts as read.
        if (newest.isOwn || state.firstVisibleItemIndex <= 1) launch { state.animateScrollToItem(0) }
        snapshotFlow { state.firstVisibleItemIndex }.first { it == 0 }
        model.appeared(newest)
    }
    if (conversation.hasOlder) {
        LaunchedEffect(state, model) {
            snapshotFlow {
                state.layoutInfo.run { visibleItemsInfo.lastOrNull()?.takeIf { it.index == totalItemsCount - 1 }?.key }
            }.collect { oldest -> if (oldest != null) model.loadOlder() }
        }
    }
    // The list looks for the message at its bottom edge no further than 100 rows from where it was, and
    // the chat can go on by more at once.
    SideEffect {
        val lowest = state.layoutInfo.visibleItemsInfo.find { it.index == state.firstVisibleItemIndex }
        if (lowest == null || lowest.index <= 1) return@SideEffect
        val index = conversation.messages.asReversed().indexOfFirst { it.id == lowest.key }
        if (index > lowest.index + 100) state.requestScrollToItem(index, state.firstVisibleItemScrollOffset)
    }
    LazyColumn(
        Modifier.fillMaxSize().indication(interactions, LocalIndication.current)
            .onKeyEvent {
                val pages = when (it.key) {
                    Key.PageUp -> 1
                    Key.PageDown -> -1
                    else -> return@onKeyEvent false
                }
                if (it.type == KeyEventType.KeyDown) {
                    state.dispatchRawDelta(pages * state.layoutInfo.viewportSize.height.toFloat())
                }
                true
            }
            .focusRequester(focus)
            .focusProperties {
                next = composer
                down = composer
            }
            .focusable(conversation.messages.isNotEmpty(), interactions),
        state, reverseLayout = true,
        verticalArrangement = Arrangement.spacedBy(8.dp, Alignment.Bottom),
        contentPadding = PaddingValues(16.dp),
    ) {
        items(conversation.messages.asReversed(), key = { it.id }) { MessageRow(it, model) }
    }
}

@Composable
private fun MessageRow(message: ChatMessage, model: ConversationModel) {
    if (message.content is ChatMessage.Content.System) {
        Text(
            message.content.text, Modifier.fillMaxWidth(), color = MaterialTheme.colorScheme.onSurfaceVariant,
            textAlign = TextAlign.Center, style = MaterialTheme.typography.bodySmall)
        return
    }
    val colors = MaterialTheme.colorScheme
    Column(
        Modifier.fillMaxWidth().padding(start = if (message.isOwn) 40.dp else 0.dp, end = if (message.isOwn) 0.dp else 40.dp),
        horizontalAlignment = if (message.isOwn) Alignment.End else Alignment.Start,
        verticalArrangement = Arrangement.spacedBy(2.dp),
    ) {
        if (!message.isOwn) Footnote(message.senderName)
        Surface(
            Modifier.widthIn(max = 480.dp), RoundedCornerShape(16.dp),
            color = if (message.isOwn) colors.primaryContainer else colors.surfaceContainerHigh,
            contentColor = if (message.isOwn) colors.onPrimaryContainer else colors.onSurface,
        ) {
            SelectionContainer {
                Text(message.content.text, Modifier.padding(horizontal = 12.dp, vertical = 8.dp))
            }
        }
        Row(horizontalArrangement = Arrangement.spacedBy(4.dp), verticalAlignment = Alignment.CenterVertically) {
            Footnote(DateFormat.getTimeFormat(LocalContext.current).format(Date.from(message.sentAt)))
            message.delivery?.let { delivery -> DeliverySymbol(delivery) { NotSent(message, model) } }
        }
    }
}

@Composable
private fun DeliverySymbol(delivery: ChatMessage.Delivery, notSent: @Composable () -> Unit) {
    val colors = MaterialTheme.colorScheme
    val size = Modifier.size(16.dp)
    when (delivery) {
        ChatMessage.Delivery.Pending -> Icon(
            painterResource(R.drawable.ic_schedule), stringResource(R.string.delivery_pending), size,
            tint = colors.onSurfaceVariant)
        ChatMessage.Delivery.Sent -> Icon(
            painterResource(R.drawable.ic_check), stringResource(R.string.delivery_sent), size,
            tint = colors.onSurfaceVariant)
        ChatMessage.Delivery.Failed, ChatMessage.Delivery.Lost -> notSent()
    }
}

/** What can be done with a message that did not go out. */
@Composable
private fun NotSent(message: ChatMessage, model: ConversationModel) = Box {
    val colors = MaterialTheme.colorScheme
    val context = LocalContext.current
    val command = rememberCommands()
    var isOpen by remember { mutableStateOf(false) }
    Row(
        Modifier.minimumInteractiveComponentSize().clip(RoundedCornerShape(8.dp))
            .clickable(role = Role.Button) { isOpen = true }.padding(horizontal = 4.dp),
        horizontalArrangement = Arrangement.spacedBy(4.dp), verticalAlignment = Alignment.CenterVertically,
    ) {
        Icon(painterResource(R.drawable.ic_error), contentDescription = null, Modifier.size(16.dp), tint = colors.error)
        Text(
            stringResource(R.string.delivery_failed), color = colors.error,
            style = MaterialTheme.typography.bodySmall)
    }
    DropdownMenu(isOpen, { isOpen = false }) {
        @Composable
        fun choice(label: Int, isEnabled: Boolean = true, onChoice: () -> Unit) = DropdownMenuItem(
            { Text(stringResource(label)) }, { isOpen = false; onChoice() }, enabled = isEnabled)
        choice(R.string.send_again, model.canSendAgain(message)) { command { model.sendAgain(message) } }
        (message.content as? ChatMessage.Content.Text)?.let { content ->
            choice(R.string.copy) { context.copy(content.text) }
        }
        if (message.delivery == ChatMessage.Delivery.Failed) {
            choice(R.string.delete, model.canDiscard(message)) { command { model.discard(message) } }
        }
    }
}

@Composable
private fun Composer(model: ConversationModel, field: Modifier) {
    val command = rememberCommands()
    val focus = LocalFocusManager.current
    Row(
        Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp),
        horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.Bottom,
    ) {
        OutlinedTextField(
            model.draft, { model.draft = it },
            // A field of several lines takes Tab as text, which would keep the keyboard in it.
            field.weight(1f).onPreviewKeyEvent {
                if (it.key != Key.Tab) return@onPreviewKeyEvent false
                if (it.type == KeyEventType.KeyDown) {
                    focus.moveFocus(if (it.isShiftPressed) FocusDirection.Previous else FocusDirection.Next)
                }
                true
            },
            placeholder = { Text(stringResource(R.string.message_field)) },
            keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Sentences),
            maxLines = 6, shape = RoundedCornerShape(24.dp))
        FilledIconButton(
            { command { model.send() } }, Modifier.padding(bottom = 4.dp).size(48.dp), enabled = model.canSend,
        ) { Symbol(R.drawable.ic_send, label = stringResource(R.string.send)) }
    }
}
