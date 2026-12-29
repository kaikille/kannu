package app.kannu.android.views

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.key
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.keepScreenOn
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import app.kannu.android.R
import app.kannu.core.models.SignOutResult
import app.kannu.core.viewmodels.SessionModel

@Composable
fun RootView(session: SessionModel) {
    when (val phase = session.phase) {
        SessionModel.Phase.Loading -> Scaffold { Loading(Modifier.padding(it)) }
        is SessionModel.Phase.Unavailable -> Scaffold {
            Notice(R.drawable.ic_error, stringResource(R.string.error_storage_title), phase.error.text, it) {
                val command = rememberCommands()
                OutlinedButton({ command { session.load() } }) { Text(stringResource(R.string.action_retry)) }
            }
        }
        SessionModel.Phase.Welcome -> WelcomeView(session)
        is SessionModel.Phase.SigningIn -> key(phase.model) { SignInView(phase.model) }
        is SessionModel.Phase.Ready -> key(phase.account.id) { ChatsView(session, phase) }
        SessionModel.Phase.SigningOut -> Scaffold { SigningOut(Modifier.padding(it)) }
    }
    val command = rememberCommands()
    ErrorDialog(session.error) { session.error = null }
    session.incompleteSignOut?.let {
        IncompleteSignOutDialog(it) { command { session.signOutWasRead() } }
    }
    if (session.isSignOutUnfinished) UnfinishedSignOutDialog(
        onFinish = { command { session.signOut() } }, onStay = { command { session.signOutWasRead() } })
}

@Composable
private fun SigningOut(modifier: Modifier = Modifier) = Column(
    modifier.fillMaxSize().padding(32.dp).keepScreenOn(), horizontalAlignment = Alignment.CenterHorizontally,
    verticalArrangement = Arrangement.spacedBy(8.dp, Alignment.CenterVertically),
) {
    Progress(Modifier.padding(bottom = 8.dp))
    Text(stringResource(R.string.signing_out), style = MaterialTheme.typography.titleLarge)
    Text(
        stringResource(R.string.sign_out_duration), color = MaterialTheme.colorScheme.onSurfaceVariant,
        textAlign = TextAlign.Center, style = MaterialTheme.typography.bodyMedium)
}

/** Only its two answers close it: what the storage holds hangs on them. */
@Composable
private fun UnfinishedSignOutDialog(onFinish: () -> Unit, onStay: () -> Unit) = AlertDialog(
    onDismissRequest = {},
    title = { Text(stringResource(R.string.sign_out_unfinished_title)) },
    text = { DialogText(stringResource(R.string.sign_out_unfinished_text)) },
    confirmButton = {
        TextButton(onFinish, colors = ButtonDefaults.textButtonColors(contentColor = MaterialTheme.colorScheme.error)) {
            Text(stringResource(R.string.sign_out))
        }
    },
    dismissButton = { TextButton(onStay) { Text(stringResource(R.string.sign_out_stay)) } },
)

@Composable
private fun IncompleteSignOutDialog(result: SignOutResult, onDismiss: () -> Unit) {
    val lines = buildList {
        if (result.groupsNotLeft > 0) {
            add(pluralStringResource(R.plurals.sign_out_not_left, result.groupsNotLeft, result.groupsNotLeft))
        }
        if (result.groupsOfOtherDevice > 0) add(
            pluralStringResource(
                R.plurals.sign_out_other_device, result.groupsOfOtherDevice, result.groupsOfOtherDevice))
        if (result.areGroupsUnsure) add(stringResource(R.string.sign_out_groups_unsure))
        if (result.isKeyPackageLeft) add(stringResource(R.string.sign_out_key_left))
        if (result.areDevicesNotReached) add(stringResource(R.string.sign_out_devices_not_reached))
        if (result.isSharingUntold) add(stringResource(R.string.sign_out_sharing_untold))
        if (!result.isRemoved) add(stringResource(R.string.sign_out_not_removed))
    }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.sign_out)) },
        text = { DialogText(lines.joinToString("\n\n")) },
        confirmButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.ok)) } },
    )
}
