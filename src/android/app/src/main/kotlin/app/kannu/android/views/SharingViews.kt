package app.kannu.android.views

import android.Manifest
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.provider.Settings
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.annotation.StringRes
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.displayCutout
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.systemBars
import androidx.compose.foundation.layout.union
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.core.app.NotificationManagerCompat
import androidx.core.content.edit
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LifecycleEventEffect
import app.kannu.android.LocationService
import app.kannu.android.R
import app.kannu.core.location.LocationShares
import app.kannu.core.location.LocationSource
import app.kannu.core.viewmodels.LocationSharesModel
import app.kannu.core.viewmodels.ShareTrouble
import java.time.Duration
import java.time.Instant

/** What the phone allows, read again each time Kannu comes back from its settings. */
private class Allowed(val location: LocationSource.Access, val isLocationOn: Boolean, val showsNotifications: Boolean)

@Composable
private fun rememberAllowed(locations: LocationSharesModel): Allowed {
    val context = LocalContext.current
    fun read() = Allowed(
        locations.source.access, locations.source.isOn, NotificationManagerCompat.from(context).areNotificationsEnabled())
    var allowed by remember { mutableStateOf(read()) }
    LifecycleEventEffect(Lifecycle.Event.ON_RESUME) { allowed = read() }
    return allowed
}

/** Where a start stands between the switch and the share. */
private enum class Step { Reason, HowLong, Denied }

/**
 * Asks what a share needs: once why the location is asked for, then Android's own question, and each time
 * for how long. Nothing is shared before that last answer.
 */
@Composable
private fun rememberStart(locations: LocationSharesModel, groupId: String, title: String): () -> Unit {
    val context = LocalContext.current.applicationContext
    var step: Step? by remember { mutableStateOf(null) }
    val asked = remember { context.getSharedPreferences("asked", Context.MODE_PRIVATE) }
    fun isAllowed() = locations.source.access != LocationSource.Access.None
    val request = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        step = if (isAllowed()) Step.HowLong else Step.Denied
    }
    when (step) {
        Step.Reason -> ShareReason(
            onContinue = {
                asked.edit { putBoolean(Manifest.permission.ACCESS_FINE_LOCATION, true) }
                step = null
                request.launch(permissions)
            },
            onDismiss = { step = null })
        Step.HowLong -> ShareDuration(
            title,
            onPick = {
                step = null
                LocationService.start(context, locations) { start(groupId, it) }
            },
            onDismiss = { step = null })
        Step.Denied -> LocationDenied(R.string.share_denied) { step = null }
        null -> {}
    }
    return {
        val wasExplained = asked.getBoolean(Manifest.permission.ACCESS_FINE_LOCATION, false)
        when {
            !wasExplained -> step = Step.Reason
            isAllowed() -> step = Step.HowLong
            else -> request.launch(permissions)
        }
    }
}

/** Android takes the precise one only together with the rough one. */
internal val locationPermissions =
    arrayOf(Manifest.permission.ACCESS_FINE_LOCATION, Manifest.permission.ACCESS_COARSE_LOCATION)

private val permissions = buildList {
    addAll(locationPermissions)
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) add(Manifest.permission.POST_NOTIFICATIONS)
}.toTypedArray()

/** Goes on with the shares that wait for the person, or says why the phone does not let it. */
@Composable
private fun rememberGoOn(locations: LocationSharesModel): () -> Unit {
    val context = LocalContext.current.applicationContext
    return { LocationService.start(context, locations) { goOn() } }
}

/** Kannu's own page before Android's question. */
@Composable
internal fun ShareReason(onContinue: () -> Unit, onDismiss: () -> Unit) = AlertDialog(
    onDismissRequest = onDismiss,
    title = { Text(stringResource(R.string.share_reason_title)) },
    text = {
        val asksForNotifications = Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
            LocalContext.current.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) !=
            PackageManager.PERMISSION_GRANTED
        Column(Modifier.scrolling(), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Text(stringResource(R.string.share_reason_who))
            Text(stringResource(R.string.share_reason_closed))
            Text(stringResource(R.string.share_reason_stop))
            if (asksForNotifications) Text(stringResource(R.string.share_reason_notifications))
        }
    },
    confirmButton = { TextButton(onContinue) { Text(stringResource(R.string.share_reason_continue)) } },
    dismissButton = { TextButton(onDismiss) { Text(stringResource(R.string.cancel)) } },
)

@Composable
internal fun ShareDuration(title: String, onPick: (Long?) -> Unit, onDismiss: () -> Unit) = AlertDialog(
    onDismissRequest = onDismiss,
    title = { Text(stringResource(R.string.share_how_long, title)) },
    text = {
        Column(Modifier.verticalScroll(rememberScrollState())) {
            Text(stringResource(R.string.share_how_long_text), Modifier.padding(bottom = 8.dp))
            @Composable
            fun choice(label: Int, until: () -> Instant?) = Text(
                stringResource(label),
                Modifier.fillMaxWidth().clickable(role = Role.Button) { onPick(until()?.epochSecond) }
                    .heightIn(min = 48.dp).padding(vertical = 14.dp),
                color = MaterialTheme.colorScheme.primary, style = MaterialTheme.typography.titleMedium)
            choice(R.string.share_an_hour) { Instant.now() + Duration.ofHours(1) }
            choice(R.string.share_today) { endOfDay() }
            choice(R.string.share_until_stopped) { null }
        }
    },
    confirmButton = {},
    dismissButton = { TextButton(onDismiss) { Text(stringResource(R.string.cancel)) } },
)

@Composable
internal fun LocationDenied(@StringRes text: Int, onDismiss: () -> Unit) {
    val context = LocalContext.current
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(stringResource(R.string.share_denied_title)) },
        text = { DialogText(stringResource(text)) },
        confirmButton = {
            TextButton({
                onDismiss()
                context.openAppSettings()
            }) { Text(stringResource(R.string.open_settings)) }
        },
        dismissButton = { TextButton(onDismiss) { Text(stringResource(R.string.cancel)) } },
    )
}

/**
 * The person's own share with one chat: the switch, how a start gets on and what the others miss.
 * [canShare] is the chat's rule on what this device may send there. Stop needs none.
 */
@Composable
internal fun OwnShare(
    locations: LocationSharesModel, groupId: String, title: String, canShare: Boolean, isElsewhere: Boolean,
) {
    val context = LocalContext.current
    val command = rememberCommands()
    val begin = rememberStart(locations, groupId, title)
    val goOn = rememberGoOn(locations)
    val share = locations.own.find { it.groupId == groupId }
    val start = locations.start?.takeIf { it.groupId == groupId }
    val isStarting = start is LocationSharesModel.Start.Trying
    val isStopping = groupId in locations.stopping
    val isOn = share != null || isStarting
    val isFree = isOn || canShare && locations.start !is LocationSharesModel.Start.Trying
    Column(Modifier.padding(horizontal = 16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Row(
            Modifier.fillMaxWidth()
                .toggleable(isOn, enabled = isFree && !isStopping, role = Role.Switch) {
                    if (it) begin() else command { locations.stop(groupId) }
                }
                .heightIn(min = 56.dp),
            horizontalArrangement = Arrangement.spacedBy(16.dp), verticalAlignment = Alignment.CenterVertically,
        ) {
            Column(Modifier.weight(1f)) {
                Text(stringResource(R.string.share_switch), style = MaterialTheme.typography.titleMedium)
                Footnote(when {
                    isStopping -> stringResource(R.string.share_stopping)
                    share != null -> context.shareEnd(share.until).replaceFirstChar(Char::uppercase)
                    isStarting -> stringResource(
                        if (start.isWaiting) R.string.share_waiting
                        else R.string.share_starting)
                    else -> stringResource(R.string.share_switch_text)
                }, Modifier.semantics { liveRegion = LiveRegionMode.Polite })
            }
            Switch(isOn, onCheckedChange = null, enabled = isFree && !isStopping)
        }
        if (isStarting) OutlinedButton(locations::giveUp) { Text(stringResource(R.string.share_give_up)) }
        if (start is LocationSharesModel.Start.Failed) Trouble(stringResource(
            if (start.hasNoAnswer) R.string.share_failed_no_answer else R.string.share_failed))
        if (share != null) ShareTroubles(locations, share, goOn)
        if (isElsewhere) {
            Text(stringResource(R.string.share_elsewhere), style = MaterialTheme.typography.bodyMedium)
            OutlinedButton({ command { locations.stop(groupId) } }, enabled = !isStopping) {
                Text(stringResource(R.string.share_stop))
            }
        }
    }
}

@Composable
private fun ShareTroubles(
    locations: LocationSharesModel, share: LocationShares.Own, goOn: () -> Unit,
) {
    val context = LocalContext.current
    val allowed = rememberAllowed(locations)
    if (locations.isPaused) {
        Trouble(stringResource(R.string.share_paused_text))
        Button(goOn) { Text(stringResource(R.string.share_go_on)) }
        return
    }
    if (!allowed.isLocationOn) {
        Trouble(stringResource(R.string.share_location_off))
        OutlinedButton({ context.openLocationSettings() }) { Text(stringResource(R.string.share_location_settings)) }
    } else {
        if (locations.hasNoPosition) Trouble(stringResource(R.string.share_no_position))
        if (allowed.location == LocationSource.Access.Rough) {
            Trouble(stringResource(R.string.share_rough))
            OutlinedButton({ context.openAppSettings() }) { Text(stringResource(R.string.open_settings)) }
        }
    }
    ShareTrouble.of(share, System.currentTimeMillis() / 1000)?.let { Trouble(context.text(it)) }
    if (!allowed.showsNotifications) Footnote(stringResource(R.string.share_no_notifications))
}

private fun Context.openLocationSettings() = startActivity(Intent(Settings.ACTION_LOCATION_SOURCE_SETTINGS))

@Composable
private fun Trouble(text: String) = Row(
    Modifier.fillMaxWidth().semantics(mergeDescendants = true) { liveRegion = LiveRegionMode.Polite },
    horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically,
) {
    Symbol(R.drawable.ic_error)
    Text(text, style = MaterialTheme.typography.bodyMedium)
}

/** With whom the phone shares, on every screen of Kannu while it does. [titleOf] is null for a chat not read yet. */
@Composable
fun SharingBar(locations: LocationSharesModel, titleOf: (String) -> String?, onOpen: (String) -> Unit) {
    val context = LocalContext.current
    val command = rememberCommands()
    val goOn = rememberGoOn(locations)
    val own = locations.own
    val start = locations.start as? LocationSharesModel.Start.Trying
    val groups = own.map { it.groupId } + listOfNotNull(start?.groupId)
    if (groups.isEmpty()) return
    val chat = stringResource(R.string.share_a_chat)
    Surface(color = MaterialTheme.colorScheme.secondaryContainer) {
        val edges = WindowInsets.systemBars.union(WindowInsets.displayCutout)
        Row(
            Modifier.fillMaxWidth().clickable { onOpen(groups.first()) }
                .windowInsetsPadding(edges.only(WindowInsetsSides.Top + WindowInsetsSides.Horizontal))
                .padding(horizontal = 16.dp, vertical = 4.dp),
            horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically,
        ) {
            Symbol(if (locations.isPaused) R.drawable.ic_location_off else R.drawable.ic_location_on)
            // With a large font the buttons go below the text, which they would cut off.
            FlowRow(
                Modifier.weight(1f), horizontalArrangement = Arrangement.spacedBy(12.dp, Alignment.End),
                itemVerticalAlignment = Alignment.CenterVertically,
            ) {
                Column(Modifier.widthIn(min = 110.dp * LocalDensity.current.fontScale).weight(1f)) {
                    Text(
                        stringResource(if (locations.isPaused) R.string.share_paused else R.string.share_title),
                        maxLines = 2, overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.titleSmall)
                    Text(
                        when {
                            groups.size > 1 -> pluralStringResource(R.plurals.share_with, groups.size, groups.size)
                            start != null ->
                                stringResource(R.string.share_line_starting, titleOf(start.groupId) ?: chat)
                            else -> stringResource(
                                R.string.share_line, titleOf(own[0].groupId) ?: chat, context.shareEnd(own[0].until))
                        },
                        maxLines = 2, overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.bodySmall)
                }
                Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    if (locations.isPaused) TextButton(goOn) { Text(stringResource(R.string.share_go_on)) }
                    TextButton({ command { locations.stopAll() } }, enabled = locations.stopping.isEmpty()) {
                        Text(stringResource(if (groups.size > 1) R.string.share_stop_all else R.string.share_stop))
                    }
                }
            }
        }
    }
}

/** Every chat this phone shares with, for the profile. */
@Composable
fun SharesList(locations: LocationSharesModel, titleOf: (String) -> String?) {
    val own = locations.own
    if (own.isEmpty()) return
    val context = LocalContext.current
    val command = rememberCommands()
    val goOn = rememberGoOn(locations)
    SectionTitle(stringResource(if (locations.isPaused) R.string.share_paused else R.string.share_title))
    for (share in own) Row(
        Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(Modifier.weight(1f)) {
            Text(titleOf(share.groupId) ?: stringResource(R.string.share_a_chat))
            Footnote(context.shareEnd(share.until).replaceFirstChar(Char::uppercase))
        }
        OutlinedButton({ command { locations.stop(share.groupId) } }, enabled = share.groupId !in locations.stopping) {
            Text(stringResource(R.string.share_stop))
        }
    }
    ButtonRow {
        if (locations.isPaused) Button(goOn) { Text(stringResource(R.string.share_go_on)) }
        if (own.size > 1) OutlinedButton(
            { command { locations.stopAll() } }, enabled = locations.stopping.isEmpty(),
        ) { Text(stringResource(R.string.share_stop_all)) }
    }
}

/** What a stop left to do, and what went wrong with the shares, over whatever is on the screen. */
@Composable
fun SharingDialogs(locations: LocationSharesModel, titleOf: (String) -> String?) {
    val resources = LocalResources.current
    val chat = stringResource(R.string.share_a_chat)
    val told = locations.end?.let { resources.text(it, titleOf(it.groupId) ?: chat) }
    if (told != null) AlertDialog(
        onDismissRequest = locations::endWasRead,
        title = { Text(stringResource(R.string.share_heading)) },
        text = { DialogText(told) },
        confirmButton = { TextButton(locations::endWasRead) { Text(stringResource(R.string.ok)) } },
    )
    ErrorDialog(locations.error) { locations.error = null }
}
