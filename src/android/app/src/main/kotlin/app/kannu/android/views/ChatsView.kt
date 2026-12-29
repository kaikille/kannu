package app.kannu.android.views

import android.text.format.DateUtils
import androidx.activity.compose.BackHandler
import androidx.annotation.DrawableRes
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.consumeWindowInsets
import androidx.compose.foundation.layout.displayCutout
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.systemBars
import androidx.compose.foundation.layout.union
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.Badge
import androidx.compose.material3.Button
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import app.kannu.android.R
import app.kannu.core.models.Chat
import app.kannu.core.viewmodels.ChatListModel
import app.kannu.core.viewmodels.LocationSharesModel
import app.kannu.core.viewmodels.SessionModel
import app.kannu.core.viewmodels.VoiceRoomModel
import java.time.Instant

private enum class Screen { NewGroup, Profile }

/** The account's chats, and over them the chat, the new group or the key that is open. */
@Composable
fun ChatsView(session: SessionModel, ready: SessionModel.Phase.Ready) {
    val account = ready.account
    val service = ready.service
    val voiceRoom = ready.voiceRoom
    val locations = ready.locations
    val list = remember { ChatListModel(account, service, beforeAccepting = locations::endBeforeAccepting) }
    val conversations = ready.conversations
    val connection = ready.connection
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    var openChat: String? by rememberSaveable { mutableStateOf(null) }
    var screen: Screen? by rememberSaveable { mutableStateOf(null) }
    LaunchedEffect(list) { list.observe() }
    LaunchedEffect(connection, lifecycle) {
        lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) { connection.observe() }
    }
    LaunchedEffect(locations, lifecycle) {
        lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) { locations.observe() }
    }
    LaunchedEffect(list, locations) {
        snapshotFlow { list.chats.map { it.id } }.collect(locations::follow)
    }
    val resources = LocalResources.current
    val titleOf = { groupId: String -> list.chats.firstOrNull { it.id == groupId }?.title?.text(resources) }
    BackHandler(openChat != null || screen != null) {
        screen = null
        openChat = null
    }

    val chat = openChat
    UnderSharingBar(locations, titleOf, onOpen = { screen = null; openChat = it }) {
        when {
            screen == Screen.NewGroup -> NewGroupView(account, service, onClose = { screen = null }) {
                screen = null
                openChat = it
            }
            screen == Screen.Profile -> ProfileView(session, ready, titleOf) { screen = null }
            chat != null -> key(chat) {
                ConversationView(
                    remember { conversations.of(chat) }, service, voiceRoom, locations, connection.isLost,
                ) { openChat = null }
            }
            else -> ChatList(
                list, session, voiceRoom, connection.isLost, onOpen = { openChat = it },
                onProfile = { screen = Screen.Profile }, onNewGroup = { screen = Screen.NewGroup })
        }
    }
    SharingDialogs(locations, titleOf)
    ErrorDialog(list.error) { list.error = null }
    conversations.failed?.let { failed ->
        ErrorDialog(failed.error, failed.conversation?.title?.text ?: stringResource(R.string.app_name)) {
            failed.closeError()
        }
    }
    ErrorDialog(voiceRoom.error) { voiceRoom.error = null }
}

/** Every screen, below the bar of this phone's own shares while there are any. */
@Composable
private fun UnderSharingBar(
    locations: LocationSharesModel, titleOf: (String) -> String?, onOpen: (String) -> Unit,
    screen: @Composable () -> Unit,
) = Column {
    val isSharing = locations.own.isNotEmpty() || locations.start is LocationSharesModel.Start.Trying
    val top = WindowInsets.systemBars.union(WindowInsets.displayCutout).only(WindowInsetsSides.Top)
    if (isSharing) SharingBar(locations, titleOf, onOpen)
    Box(Modifier.weight(1f).then(if (isSharing) Modifier.consumeWindowInsets(top) else Modifier)) { screen() }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun ChatList(
    list: ChatListModel, session: SessionModel, voiceRoom: VoiceRoomModel, isConnectionLost: Boolean,
    onOpen: (String) -> Unit, onProfile: () -> Unit, onNewGroup: () -> Unit,
) = Scaffold(
    topBar = {
        TopAppBar(
            title = { Text(stringResource(R.string.chats)) },
            actions = {
                IconButton(onProfile) {
                    Symbol(R.drawable.ic_account_circle, label = stringResource(R.string.your_key))
                }
                IconButton(onNewGroup) {
                    Symbol(R.drawable.ic_edit_square, label = stringResource(R.string.new_group))
                }
            },
        )
    },
    bottomBar = {
        voiceRoom.joinedGroupId?.let { groupId ->
            JoinedRoomBar(voiceRoom, list.chats.firstOrNull { it.id == groupId }?.title?.text) { onOpen(groupId) }
        }
    },
) { padding ->
    Column(Modifier.fillMaxSize().padding(padding)) {
        if (isConnectionLost) StatusRow(R.drawable.ic_error, stringResource(R.string.no_relay))
        session.pendingSetup?.let { StatusRow(R.drawable.ic_sync, stringResource(it.text)) }
        list.listError?.let { StatusRow(R.drawable.ic_error, stringResource(R.string.chats_not_read, it.text)) }
        when {
            !list.isLoaded -> Loading()
            list.chats.isEmpty() && list.invitations.isEmpty() -> Notice(
                R.drawable.ic_forum, stringResource(R.string.no_chats_title),
                stringResource(R.string.no_chats_text))
            else -> LazyColumn(Modifier.fillMaxSize()) {
                if (list.invitations.isNotEmpty()) {
                    item { SectionTitle(stringResource(R.string.invitations), Modifier.padding(horizontal = 16.dp)) }
                    items(list.invitations, key = { it.id }) { InvitationRow(it, list) }
                    item { HorizontalDivider() }
                }
                items(list.chats, key = { it.id }) { chat -> ChatRow(chat, voiceRoom) { onOpen(chat.id) } }
            }
        }
    }
}

/** What the whole list or the chat waits for. TalkBack reads it when it comes. */
@Composable
fun StatusRow(@DrawableRes icon: Int, text: String) {
    Row(
        Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Symbol(icon)
        Footnote(text, Modifier.semantics { liveRegion = LiveRegionMode.Polite })
    }
    HorizontalDivider()
}

@Composable
private fun ChatRow(chat: Chat, voiceRoom: VoiceRoomModel, onOpen: () -> Unit) = Row(
    Modifier.fillMaxWidth().clickable(onClick = onOpen).padding(horizontal = 16.dp, vertical = 12.dp),
    horizontalArrangement = Arrangement.spacedBy(12.dp),
) {
    Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
        Text(
            chat.title.text, maxLines = 1, overflow = TextOverflow.Ellipsis,
            style = MaterialTheme.typography.titleMedium)
        val line = chat.draft?.let { stringResource(R.string.preview_draft, it) } ?: chat.preview?.text
        line?.let {
            Text(
                it, color = MaterialTheme.colorScheme.onSurfaceVariant, maxLines = 2,
                overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.bodyMedium)
        }
        RoomPeople(voiceRoom, chat.id)
    }
    Column(horizontalAlignment = Alignment.End, verticalArrangement = Arrangement.spacedBy(4.dp)) {
        chat.preview?.let { Footnote(relativeTime(it.sentAt)) }
        if (chat.unreadCount > 0) {
            val label = pluralStringResource(R.plurals.unread, chat.unreadCount, chat.unreadCount)
            Badge(
                Modifier.clearAndSetSemantics { contentDescription = label },
                containerColor = MaterialTheme.colorScheme.primary,
                contentColor = MaterialTheme.colorScheme.onPrimary,
            ) { Text("%d".format(chat.unreadCount)) }
        }
    }
}

private fun relativeTime(time: Instant): String = DateUtils.getRelativeTimeSpanString(
    time.toEpochMilli(), System.currentTimeMillis(), DateUtils.MINUTE_IN_MILLIS,
    DateUtils.FORMAT_ABBREV_RELATIVE,
).toString()

@Composable
private fun InvitationRow(invitation: Chat, list: ChatListModel) {
    val command = rememberCommands()
    val isFree = list.answering == null
    Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp)) {
        Text(invitation.title.text, style = MaterialTheme.typography.titleMedium)
        ButtonRow {
            Button({ command { list.accept(invitation) } }, enabled = isFree) {
                Text(stringResource(R.string.accept))
            }
            OutlinedButton({ command { list.decline(invitation) } }, enabled = isFree) {
                Text(stringResource(R.string.decline))
            }
            if (list.answering == invitation.id) Progress()
        }
    }
}
