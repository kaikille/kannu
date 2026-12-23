package app.kannu.android.views

import androidx.compose.foundation.layout.padding
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.key
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import app.kannu.android.R
import app.kannu.core.models.SignOutResult
import app.kannu.core.viewmodels.SessionModel

@Composable
fun RootView(session: SessionModel) {
    when (val phase = session.phase) {
        SessionModel.Phase.Loading -> Scaffold { Loading(Modifier.padding(it)) }
        is SessionModel.Phase.Unavailable -> Scaffold {
            Notice(R.drawable.ic_error, stringResource(R.string.error_storage_title), phase.error.text, it)
        }
        SessionModel.Phase.Welcome -> WelcomeView(session)
        is SessionModel.Phase.SigningIn -> key(phase.model) { SignInView(phase.model) }
        is SessionModel.Phase.Ready -> key(phase.account.id) { ChatsView(session, phase) }
    }
    ErrorDialog(session.error) { session.error = null }
    session.incompleteSignOut?.let { IncompleteSignOutDialog(it) { session.incompleteSignOut = null } }
}

@Composable
private fun IncompleteSignOutDialog(result: SignOutResult, onDismiss: () -> Unit) {
    val lines = buildList {
        if (result.groupsNotLeft > 0) {
            add(pluralStringResource(R.plurals.sign_out_not_left, result.groupsNotLeft, result.groupsNotLeft))
        }
        if (result.isKeyPackageLeft) add(stringResource(R.string.sign_out_key_left))
        if (result.areDevicesNotReached) add(stringResource(R.string.sign_out_devices_not_reached))
        if (!result.isRemoved) add(stringResource(R.string.sign_out_not_removed))
    }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.sign_out)) },
        text = { Text(lines.joinToString("\n\n")) },
        confirmButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.ok)) } },
    )
}
