package app.kannu.android.views

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.unit.dp
import app.kannu.android.R
import app.kannu.core.models.SignInCommand
import app.kannu.core.models.SignInProgress
import app.kannu.core.viewmodels.SignInModel

@Composable
fun SignInView(model: SignInModel) {
    val command = rememberCommands()
    val progress = model.progress
    fun perform(answer: SignInCommand) = command { model.perform(answer) }
    LaunchedEffect(model) { model.run() }
    BackHandler { command { model.cancel() } }

    Page(stringResource(R.string.sign_in), onBack = null, actions = {
        TextButton({ command { model.cancel() } }, enabled = !model.isWorking) {
            Text(stringResource(R.string.cancel))
        }
    }) {
        SectionTitle(stringResource(R.string.sign_in_checking))
        progress.steps.forEach { StepRow(it, model.isWorking, ::perform) }
        Footnote(stringResource(R.string.sign_in_nothing_published))
        progress.proposal?.let { Proposal(it, model.isWorking, ::perform) }
        if (progress.steps.any { it.isUnansweredNotice }) {
            SectionTitle(stringResource(R.string.sign_in_chats))
            Text(stringResource(R.string.sign_in_chats_text))
            Footnote(stringResource(progress.otherDevices.text))
        }
    }
    ErrorDialog(model.error) { model.error = null }
}

private val SignInProgress.Step.isUnansweredNotice: Boolean
    get() = kind == SignInProgress.StepKind.DeviceNotice && status == SignInProgress.Status.NeedsInput

@Composable
private fun StepRow(step: SignInProgress.Step, isWorking: Boolean, perform: (SignInCommand) -> Unit) {
    Column(Modifier.fillMaxWidth().padding(vertical = 4.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
        Row(
            Modifier.fillMaxWidth().semantics(mergeDescendants = true) {},
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(stringResource(step.kind.text), Modifier.weight(1f))
            StatusSymbol(step.status)
        }
        step.problems.forEach { Footnote(stringResource(it.text)) }
        if (step.status == SignInProgress.Status.NeedsInput || step.status == SignInProgress.Status.Failed) {
            FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                step.actions.forEach { action ->
                    OutlinedButton({ perform(action.command(step.kind)) }, enabled = !isWorking) {
                        Text(stringResource(action.text))
                    }
                }
            }
        }
    }
}

@Composable
private fun StatusSymbol(status: SignInProgress.Status) {
    val label = stringResource(status.text)
    val colors = MaterialTheme.colorScheme
    val (icon, tint) = when (status) {
        SignInProgress.Status.Checking -> {
            CircularProgressIndicator(
                Modifier.size(24.dp).semantics { contentDescription = label }, strokeWidth = 2.dp)
            return
        }
        SignInProgress.Status.Pending -> R.drawable.ic_circle to colors.outline
        SignInProgress.Status.Passed -> R.drawable.ic_check_circle to colors.primary
        SignInProgress.Status.Skipped -> R.drawable.ic_do_not_disturb_on to colors.outline
        SignInProgress.Status.NeedsInput -> R.drawable.ic_help to colors.tertiary
        SignInProgress.Status.Failed -> R.drawable.ic_warning to colors.error
    }
    Icon(painterResource(icon), label, tint = tint)
}

@Composable
private fun Proposal(proposal: SignInProgress.Proposal, isWorking: Boolean, perform: (SignInCommand) -> Unit) {
    SectionTitle(
        stringResource(
            if (proposal.step == SignInProgress.StepKind.InboxRelays) R.string.sign_in_proposed_inbox_relays
            else R.string.sign_in_proposed_relays))
    proposal.relays.forEach {
        Text(it, fontFamily = FontFamily.Monospace, style = MaterialTheme.typography.bodyMedium)
    }
    if (proposal.isInconclusive) {
        Text(stringResource(R.string.sign_in_inconclusive), color = MaterialTheme.colorScheme.error)
    }
    FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        Button({ perform(SignInCommand.ApproveProposal) }, enabled = !isWorking) {
            Text(stringResource(R.string.sign_in_publish))
        }
        OutlinedButton({ perform(SignInCommand.DiscardProposal) }, enabled = !isWorking) {
            Text(stringResource(R.string.sign_in_discard))
        }
    }
}
