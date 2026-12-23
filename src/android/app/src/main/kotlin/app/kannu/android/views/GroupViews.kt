package app.kannu.android.views

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.Button
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import app.kannu.android.R
import app.kannu.core.client.ChatService
import app.kannu.core.models.Account
import app.kannu.core.models.Member
import app.kannu.core.models.MemberOutcome
import app.kannu.core.viewmodels.InviteModel
import app.kannu.core.viewmodels.MemberEntry
import app.kannu.core.viewmodels.MembersModel
import app.kannu.core.viewmodels.NewGroupModel

@Composable
fun NewGroupView(account: Account, service: ChatService, onClose: () -> Unit, onCreated: (String) -> Unit) {
    val model = remember { NewGroupModel(account, service) }
    val command = rememberCommands()
    val created = model.createdGroupId
    LaunchedEffect(created) {
        // With everyone added there is nothing left to read here.
        if (created != null && model.notAdded.isEmpty()) onCreated(created)
    }

    // What could not be done is said on this screen, so it stays until that is known.
    BackHandler(model.isCreating) {}

    Page(stringResource(R.string.new_group), onClose.takeUnless { model.isCreating }) {
        OutlinedTextField(
            model.name, { model.name = it }, Modifier.fillMaxWidth(), enabled = !model.isCreating,
            label = { Text(stringResource(R.string.group_name)) },
            keyboardOptions = KeyboardOptions(
                capitalization = KeyboardCapitalization.Sentences, imeAction = ImeAction.Next),
            singleLine = true)
        MemberEntrySection(model.entry, isEnabled = !model.isCreating)
        NotAddedSection(model.notAdded, model.entry.members)
        if (created != null) {
            BackHandler { onCreated(created) }
            Button({ onCreated(created) }, Modifier.fillMaxWidth()) { Text(stringResource(R.string.done)) }
        } else {
            Button({ command { model.create() } }, Modifier.fillMaxWidth(), enabled = model.canCreate) {
                Text(stringResource(R.string.create))
            }
        }
        if (model.isCreating) Progress(Modifier.align(Alignment.CenterHorizontally))
    }
    ErrorDialog(model.error) { model.error = null }
}

@Composable
fun InviteView(account: Account, groupId: String, service: ChatService, onClose: () -> Unit) {
    val model = remember { InviteModel(account, groupId, service) }
    val command = rememberCommands()
    BackHandler { if (!model.isInviting) onClose() }
    LaunchedEffect(model.isDone) { if (model.isDone) onClose() }

    Page(stringResource(R.string.invite), onClose.takeUnless { model.isInviting }) {
        MemberEntrySection(model.entry, isEnabled = !model.isInviting)
        NotAddedSection(model.notAdded, model.entry.members)
        Button({ command { model.invite() } }, Modifier.fillMaxWidth(), enabled = model.canInvite) {
            Text(stringResource(R.string.invite))
        }
        if (model.isInviting) Progress(Modifier.align(Alignment.CenterHorizontally))
    }
    ErrorDialog(model.error) { model.error = null }
}

@Composable
fun MembersView(account: Account, groupId: String, service: ChatService, onClose: () -> Unit) {
    val model = remember { MembersModel(account, groupId, service) }
    BackHandler { onClose() }
    LaunchedEffect(model) { model.observe() }

    Page(stringResource(R.string.members), onClose) {
        model.members?.forEach { member ->
            Text(
                if (member.id == account.id) stringResource(R.string.member_you, member.displayName)
                else member.displayName,
                Modifier.fillMaxWidth().padding(vertical = 12.dp))
        } ?: Progress(Modifier.align(Alignment.CenterHorizontally))
    }
    ErrorDialog(model.error) { model.error = null }
}

@Composable
private fun MemberEntrySection(entry: MemberEntry, isEnabled: Boolean) {
    val command = rememberCommands()
    fun add() {
        command { entry.add() }
    }
    SectionTitle(stringResource(R.string.people))
    entry.members.forEach { member ->
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            PublicKey(member.npub, Modifier.weight(1f))
            IconButton({ entry.remove(member) }, enabled = isEnabled) {
                Symbol(R.drawable.ic_cancel, label = stringResource(R.string.remove))
            }
        }
    }
    val problem = entry.problem
    OutlinedTextField(
        entry.reference, { entry.reference = it }, Modifier.fillMaxWidth(), enabled = isEnabled,
        label = { Text(stringResource(R.string.public_key_field)) },
        supportingText = problem?.let { { Text(stringResource(it.text)) } },
        isError = problem != null,
        keyboardOptions = KeyboardOptions(
            autoCorrectEnabled = false, keyboardType = KeyboardType.Ascii, imeAction = ImeAction.Done),
        keyboardActions = KeyboardActions(onDone = { add() }),
        singleLine = true)
    OutlinedButton(::add, enabled = isEnabled && entry.hasPendingReference) { Text(stringResource(R.string.add)) }
    Footnote(stringResource(R.string.people_text), Modifier.padding(bottom = 8.dp))
}

@Composable
private fun NotAddedSection(outcomes: List<MemberOutcome>, members: List<Member>) {
    if (outcomes.isEmpty()) return
    SectionTitle(stringResource(R.string.not_added))
    outcomes.forEach { outcome ->
        Column(Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(2.dp)) {
            PublicKey(members.firstOrNull { it.id == outcome.id }?.npub ?: outcome.id)
            Footnote(stringResource(outcome.status.text))
        }
    }
}

/** A key on one line, its middle left out where it does not fit. */
@Composable
private fun PublicKey(key: String, modifier: Modifier = Modifier) = Text(
    key, modifier, fontFamily = FontFamily.Monospace, maxLines = 1, overflow = TextOverflow.MiddleEllipsis,
    style = MaterialTheme.typography.bodyMedium)
