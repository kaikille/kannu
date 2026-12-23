package app.kannu.android.views

import android.text.format.DateFormat
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.consumeWindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.text.selection.SelectionContainer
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
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.Saver
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import app.kannu.android.R
import app.kannu.core.client.ChatService
import app.kannu.core.models.Account
import app.kannu.core.models.ChatMessage
import app.kannu.core.models.Conversation
import app.kannu.core.viewmodels.ConversationModel
import java.util.Date
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch

private enum class Sheet { Invite, Members }

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun ConversationView(account: Account, groupId: String, service: ChatService, onClose: () -> Unit) {
    val model = rememberSaveable(
        saver = Saver(
            save = { it.draft },
            restore = { ConversationModel(account, groupId, service).apply { draft = it } }),
    ) { ConversationModel(account, groupId, service) }
    var sheet: Sheet? by rememberSaveable { mutableStateOf(null) }
    LaunchedEffect(model) { model.observe() }

    when (sheet) {
        Sheet.Invite -> InviteView(account, groupId, service) { sheet = null }
        Sheet.Members -> MembersView(account, groupId, service) { sheet = null }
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
            Column(Modifier.fillMaxSize().padding(padding).consumeWindowInsets(padding).imePadding()) {
                Box(Modifier.weight(1f)) {
                    model.conversation?.let { Messages(it, model) } ?: Loading()
                }
                Composer(model)
            }
        }
    }
    ErrorDialog(model.error) { model.error = null }
}

/** The newest message is the list's first item and lies at the bottom. */
@Composable
private fun Messages(conversation: Conversation, model: ConversationModel) {
    val state = rememberLazyListState()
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
    LazyColumn(
        Modifier.fillMaxSize(), state, reverseLayout = true,
        verticalArrangement = Arrangement.spacedBy(8.dp, Alignment.Bottom),
        contentPadding = PaddingValues(16.dp),
    ) {
        items(conversation.messages.asReversed(), key = { it.id }) { MessageRow(it) }
    }
}

@Composable
private fun MessageRow(message: ChatMessage) {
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
            message.delivery?.let { DeliverySymbol(it) }
        }
    }
}

@Composable
private fun DeliverySymbol(delivery: ChatMessage.Delivery) {
    val colors = MaterialTheme.colorScheme
    val size = Modifier.size(16.dp)
    when (delivery) {
        ChatMessage.Delivery.Pending -> Icon(
            painterResource(R.drawable.ic_schedule), stringResource(R.string.delivery_pending), size,
            tint = colors.onSurfaceVariant)
        ChatMessage.Delivery.Sent -> Icon(
            painterResource(R.drawable.ic_check), stringResource(R.string.delivery_sent), size,
            tint = colors.onSurfaceVariant)
        ChatMessage.Delivery.Failed -> {
            Icon(painterResource(R.drawable.ic_error), contentDescription = null, size, tint = colors.error)
            Text(
                stringResource(R.string.delivery_failed), color = colors.error,
                style = MaterialTheme.typography.bodySmall)
        }
    }
}

@Composable
private fun Composer(model: ConversationModel) {
    val command = rememberCommands()
    Row(
        Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp),
        horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.Bottom,
    ) {
        OutlinedTextField(
            model.draft, { model.draft = it }, Modifier.weight(1f),
            placeholder = { Text(stringResource(R.string.message_field)) },
            keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Sentences),
            maxLines = 6, shape = RoundedCornerShape(24.dp))
        FilledIconButton(
            { command { model.send() } }, Modifier.padding(bottom = 4.dp).size(48.dp), enabled = model.canSend,
        ) { Symbol(R.drawable.ic_send, label = stringResource(R.string.send)) }
    }
}
