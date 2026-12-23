package app.kannu.android.views

import android.content.ClipData
import android.content.ClipDescription
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.PersistableBundle
import android.provider.Settings
import androidx.annotation.DrawableRes
import androidx.compose.foundation.LocalIndication
import androidx.compose.foundation.focusable
import androidx.compose.foundation.indication
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.FlowRowScope
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.consumeWindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import app.kannu.android.KannuApplication
import app.kannu.android.R
import app.kannu.core.client.KannuError
import kotlinx.coroutines.launch

/**
 * Starts what a person asked for. It outlives the view it was asked in, so a message on its way out
 * or a group half made is not cut short when the view goes away. Only what draws the view itself,
 * such as following a chat, belongs to the view's own scope.
 */
@Composable
fun rememberCommands(): (suspend () -> Unit) -> Unit {
    val scope = (LocalContext.current.applicationContext as KannuApplication).scope
    return remember(scope) { { command -> scope.launch { command() } } }
}

/** An icon beside a text that says the same, or with a [label] of its own for TalkBack. */
@Composable
fun Symbol(@DrawableRes icon: Int, modifier: Modifier = Modifier, label: String? = null) =
    Icon(painterResource(icon), label, modifier)

@Composable
fun ErrorDialog(error: KannuError?, title: String = stringResource(R.string.app_name), onDismiss: () -> Unit) {
    if (error == null) return
    val context = LocalContext.current
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(title) },
        text = { DialogText(error.text) },
        confirmButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.ok)) } },
        dismissButton = if (error != KannuError.MicrophoneDenied) null else {
            {
                TextButton(onClick = {
                    onDismiss()
                    context.openAppSettings()
                }) { Text(stringResource(R.string.open_settings)) }
            }
        },
    )
}

/** Buttons side by side, or below each other where a large font leaves no room. */
@Composable
fun ButtonRow(content: @Composable FlowRowScope.() -> Unit) = FlowRow(
    horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(4.dp),
    itemVerticalAlignment = Alignment.CenterVertically, content = content)

/** A dialog cuts off what does not fit, as with a large font, unless its text scrolls. */
@Composable
fun DialogText(text: String) = Text(text, Modifier.scrolling())

/** Scrolls a part with nothing to press in it, which a keyboard reaches only when it takes the focus itself. */
@Composable
fun Modifier.scrolling(): Modifier {
    val state = rememberScrollState()
    val interactions = remember { MutableInteractionSource() }
    return indication(interactions, LocalIndication.current).verticalScroll(state)
        .focusable(state.canScrollForward || state.canScrollBackward, interactions)
}

/** A screen over the chats: a title, a way back and a column of parts that scrolls. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun Page(
    title: String, onBack: (() -> Unit)?, actions: @Composable RowScope.() -> Unit = {},
    content: @Composable ColumnScope.() -> Unit,
) {
    Scaffold(
        topBar = {
            TopAppBar(
                title = { Text(title) },
                navigationIcon = {
                    if (onBack != null) IconButton(onBack) {
                        Symbol(R.drawable.ic_arrow_back, label = stringResource(R.string.back))
                    }
                },
                actions = actions,
            )
        },
    ) { padding ->
        Box(
            Modifier.fillMaxSize().padding(padding).consumeWindowInsets(padding).imePadding(),
            contentAlignment = Alignment.TopCenter,
        ) {
            Column(
                Modifier.verticalScroll(rememberScrollState()).widthIn(max = 600.dp).fillMaxWidth()
                    .padding(start = 16.dp, end = 16.dp, bottom = 24.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp),
                content = content,
            )
        }
    }
}

@Composable
fun SectionTitle(text: String, modifier: Modifier = Modifier) = Text(
    text, modifier.padding(top = 16.dp).semantics { heading() }, color = MaterialTheme.colorScheme.primary,
    style = MaterialTheme.typography.titleSmall)

@Composable
fun Footnote(text: String, modifier: Modifier = Modifier) = Text(
    text, modifier, color = MaterialTheme.colorScheme.onSurfaceVariant, style = MaterialTheme.typography.bodySmall)

/** What a list shows in place of its rows. */
@Composable
fun Notice(
    @DrawableRes icon: Int, title: String, text: String?, padding: PaddingValues = PaddingValues(),
    action: @Composable () -> Unit = {},
) = Column(
    Modifier.fillMaxSize().padding(padding).verticalScroll(rememberScrollState()).padding(32.dp),
    verticalArrangement = Arrangement.spacedBy(8.dp, Alignment.CenterVertically),
    horizontalAlignment = Alignment.CenterHorizontally,
) {
    Icon(
        painterResource(icon), contentDescription = null, Modifier.size(48.dp),
        tint = MaterialTheme.colorScheme.onSurfaceVariant)
    Text(
        title, Modifier.semantics { heading() }, textAlign = TextAlign.Center,
        style = MaterialTheme.typography.titleLarge)
    if (text != null) Text(
        text, color = MaterialTheme.colorScheme.onSurfaceVariant, textAlign = TextAlign.Center,
        style = MaterialTheme.typography.bodyMedium)
    action()
}

@Composable
fun Loading(modifier: Modifier = Modifier) = Box(modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
    Progress()
}

@Composable
fun Progress(modifier: Modifier = Modifier) {
    val label = stringResource(R.string.loading)
    CircularProgressIndicator(modifier.semantics { contentDescription = label })
}

/** A sensitive text stays out of the preview Android shows of what was copied. */
fun Context.copy(text: String, isSensitive: Boolean = false) {
    val clip = ClipData.newPlainText(getString(R.string.app_name), text)
    if (isSensitive) {
        val key = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) ClipDescription.EXTRA_IS_SENSITIVE
        else "android.content.extra.IS_SENSITIVE"
        clip.description.extras = PersistableBundle().apply { putBoolean(key, true) }
    }
    getSystemService(ClipboardManager::class.java).setPrimaryClip(clip)
}

fun Context.share(text: String) {
    val send = Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, text)
    startActivity(Intent.createChooser(send, null))
}

fun Context.openAppSettings() =
    startActivity(Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", packageName, null)))
