package app.kannu.android.views

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.DialogProperties
import androidx.compose.ui.window.SecureFlagPolicy
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LifecycleEventEffect
import app.kannu.android.R
import app.kannu.core.models.OnlyAdminChats
import app.kannu.core.viewmodels.SecretKeyModel
import app.kannu.core.viewmodels.SessionModel
import app.kannu.core.viewmodels.SignOutModel
import kotlinx.coroutines.launch

@Composable
fun ProfileView(session: SessionModel, ready: SessionModel.Phase.Ready, onClose: () -> Unit) {
    val account = ready.account
    val context = LocalContext.current
    val command = rememberCommands()
    val scope = rememberCoroutineScope()
    val secret = remember { SecretKeyModel(account, ready.service) }
    var asksToSignOut by remember { mutableStateOf(false) }

    Page(stringResource(R.string.your_key), onClose) {
        SectionTitle(stringResource(R.string.name))
        Text(account.displayName)

        SectionTitle(stringResource(R.string.public_key))
        SelectionContainer {
            Text(account.npub, fontFamily = FontFamily.Monospace, style = MaterialTheme.typography.bodyMedium)
        }
        FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            OutlinedButton({ context.copy(account.npub) }) {
                Symbol(R.drawable.ic_content_copy, Modifier.padding(end = 8.dp).size(18.dp))
                Text(stringResource(R.string.copy))
            }
            OutlinedButton({ context.share(account.npub) }) {
                Symbol(R.drawable.ic_share, Modifier.padding(end = 8.dp).size(18.dp))
                Text(stringResource(R.string.share))
            }
        }
        Footnote(stringResource(R.string.public_key_text))
        session.pendingSetup?.let { Footnote(stringResource(it.text), Modifier.padding(top = 8.dp)) }

        SectionTitle(stringResource(R.string.secret_key))
        Footnote(stringResource(R.string.secret_key_text))
        OutlinedButton({ scope.launch { secret.show() } }) { Text(stringResource(R.string.secret_key_show)) }

        SectionTitle(stringResource(R.string.sign_out))
        OutlinedButton(
            { asksToSignOut = true }, enabled = !session.isWorking,
            colors = ButtonDefaults.outlinedButtonColors(contentColor = MaterialTheme.colorScheme.error),
        ) { Text(stringResource(R.string.sign_out)) }
        if (session.isWorking) {
            Footnote(stringResource(R.string.signing_out))
            Progress(Modifier.align(Alignment.CenterHorizontally))
        }
    }

    if (asksToSignOut) SignOutDialog(
        model = remember { SignOutModel(account, ready.service) },
        onShowKey = {
            asksToSignOut = false
            scope.launch { secret.show() }
        },
        onSignOut = {
            asksToSignOut = false
            command { session.signOut() }
        },
        onDismiss = { asksToSignOut = false })
    secret.secretKey?.let { SecretKeyDialog(it, secret::hide) }
    LifecycleEventEffect(Lifecycle.Event.ON_STOP) { secret.hide() }
    DisposableEffect(secret) { onDispose(secret::hide) }
    ErrorDialog(secret.error) { secret.error = null }
}

@Composable
internal fun SignOutDialog(
    model: SignOutModel, onShowKey: () -> Unit, onSignOut: () -> Unit, onDismiss: () -> Unit,
) {
    val chats = model.onlyAdminChats
    LaunchedEffect(model) { model.check() }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.sign_out_title)) },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Text(stringResource(R.string.sign_out_text))
                OutlinedButton(onShowKey) { Text(stringResource(R.string.secret_key_show)) }
                if (chats == null) Progress(Modifier.align(Alignment.CenterHorizontally)) else OnlyAdminOf(chats)
                Text(stringResource(R.string.sign_out_duration))
            }
        },
        confirmButton = {
            TextButton(
                onSignOut, enabled = chats != null,
                colors = ButtonDefaults.textButtonColors(contentColor = MaterialTheme.colorScheme.error),
            ) { Text(stringResource(R.string.sign_out)) }
        },
        dismissButton = { TextButton(onDismiss) { Text(stringResource(R.string.cancel)) } },
    )
}

@Composable
private fun OnlyAdminOf(chats: OnlyAdminChats) {
    if (chats.titles.isNotEmpty()) {
        Text(stringResource(R.string.sign_out_only_admin))
        for (title in chats.titles) Text(title.text, fontWeight = FontWeight.Bold)
    }
    if (!chats.isComplete) Text(stringResource(R.string.sign_out_not_checked))
}

/** The one place that shows the account's key. Screenshots and the recent apps leave it blank. */
@Composable
private fun SecretKeyDialog(key: String, onDismiss: () -> Unit) {
    val context = LocalContext.current
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.secret_key)) },
        text = {
            Column(
                Modifier.fillMaxWidth().verticalScroll(rememberScrollState()),
                verticalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                Text(key, fontFamily = FontFamily.Monospace)
                Text(stringResource(R.string.secret_key_text))
            }
        },
        confirmButton = { TextButton(onDismiss) { Text(stringResource(R.string.close)) } },
        dismissButton = {
            TextButton({ context.copy(key, isSensitive = true) }) { Text(stringResource(R.string.copy)) }
        },
        properties = DialogProperties(securePolicy = SecureFlagPolicy.SecureOn),
    )
}
