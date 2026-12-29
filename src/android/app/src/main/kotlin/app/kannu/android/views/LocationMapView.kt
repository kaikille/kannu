package app.kannu.android.views

import android.content.ActivityNotFoundException
import android.content.Context
import android.content.Intent
import android.widget.Toast
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.displayCutout
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.systemBars
import androidx.compose.foundation.layout.union
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.BottomSheetDefaults
import androidx.compose.material3.BottomSheetScaffold
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.IconButton
import androidx.compose.material3.LocalContentColor
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.SmallFloatingActionButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.LocalResources
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.min
import androidx.core.content.edit
import androidx.core.net.toUri
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import app.kannu.android.R
import app.kannu.core.location.LocationSource
import app.kannu.core.location.MapFrame
import app.kannu.core.location.MapPerson
import app.kannu.core.location.Position
import app.kannu.core.location.distanceTo
import app.kannu.core.viewmodels.LocationMapModel
import java.util.Locale
import kotlinx.coroutines.launch

/** The members of one chat on the map, and below it who shares and the person's own switch. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun LocationMapView(model: LocationMapModel, title: String, canShare: Boolean, onClose: () -> Unit) {
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    val camera = remember(model) { MapCamera() }
    BackHandler(onBack = onClose)
    var pickedId: String? by rememberSaveable { mutableStateOf(null) }
    LaunchedEffect(model, lifecycle) { lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) { model.observe() } }

    val people = model.people
    val here = model.locations.here
    // This phone knows its own place better than what it last sent.
    val marks = people.orEmpty().mapNotNull { person ->
        val position = (if (person.isOwn) here else null) ?: person.position ?: return@mapNotNull null
        Mark(person.accountId, person.name, person.isOwn, position)
    }
    val window = LocalWindowInfo.current.containerDpSize
    val third = window.height / 3
    val density = LocalDensity.current
    val sides = horizontalBars()
    val direction = LocalLayoutDirection.current
    val side = maxOf(sides.getLeft(density, direction), sides.getRight(density, direction))
    BottomSheetScaffold(
        sheetPeekHeight = third,
        sheetMaxWidth = min(BottomSheetDefaults.SheetMaxWidth, window.width - with(density) { side.toDp() } * 2),
        sheetContent = {
            // Always taller than its lowest place. As tall, the sheet would count as dragged up, and every
            // line that a share adds would push it further over the map.
            People(model, title, canShare, pickedId, Modifier.heightIn(third, third * 2)) { person ->
                pickedId = person.accountId.takeIf { it != pickedId }
            }
        },
        topBar = {
            TopAppBar(
                title = { Text(title, maxLines = 1, overflow = TextOverflow.Ellipsis) },
                navigationIcon = {
                    IconButton(onClose) { Symbol(R.drawable.ic_arrow_back, label = stringResource(R.string.back)) }
                })
        },
    ) { padding ->
        // The lines at the top lie over the map, and nobody is to be under them.
        var top by remember { mutableIntStateOf(0) }
        val edges = with(density) { MapEdges(side, top, side, padding.calculateBottomPadding().roundToPx()) }
        val picked = marks.find { it.id == pickedId }
        // Whoever is picked in the list comes into sight.
        LaunchedEffect(picked?.id) { picked?.let { camera.show(it.position, edges) } }
        Box(Modifier.fillMaxSize()) {
            when {
                people == null -> Loading(Modifier.padding(padding))
                marks.isEmpty() -> Text(
                    stringResource(if (people.none { it.isSharing }) R.string.map_nobody else R.string.map_no_position),
                    Modifier.align(Alignment.Center).padding(padding).padding(32.dp),
                    color = MaterialTheme.colorScheme.onSurfaceVariant, textAlign = TextAlign.Center)
                else -> PeopleMap(camera, marks, pickedId, edges, Modifier.fillMaxSize()) { pickedId = it }
            }
            Column(Modifier.align(Alignment.TopCenter).fillMaxWidth().onSizeChanged { top = it.height }) {
                PicturesNotice()
                if (camera.isFailing) Surface(color = MaterialTheme.colorScheme.surfaceContainer) {
                    Box(Modifier.windowInsetsPadding(sides)) {
                        StatusRow(R.drawable.ic_error, stringResource(R.string.map_not_loaded))
                    }
                }
            }
            Row(
                Modifier.align(Alignment.BottomCenter).fillMaxWidth().padding(padding).windowInsetsPadding(sides)
                    .padding(8.dp),
                horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.Bottom,
            ) {
                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                    if (marks.isNotEmpty()) {
                        Scale(camera)
                        Credit()
                    }
                }
                Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                    if (marks.isNotEmpty()) SmallFloatingActionButton({
                        pickedId = null
                        camera.showEveryone()
                    }) { Symbol(R.drawable.ic_zoom_out_map, label = stringResource(R.string.map_everyone)) }
                    HereButton(model) { camera.show(it, edges) }
                }
            }
        }
    }
    ErrorDialog(model.error, stringResource(R.string.map)) { model.error = null }
}

/** Where the system's bars or a camera lie at the sides, as on a phone on its side. */
@Composable
private fun horizontalBars() =
    WindowInsets.systemBars.union(WindowInsets.displayCutout).only(WindowInsetsSides.Horizontal)

/** Shows this phone on its own map, and asks for the location when nobody has yet. It shares nothing. */
@Composable
private fun HereButton(model: LocationMapModel, onFound: (Position) -> Unit) {
    val scope = rememberCoroutineScope()
    val source = model.locations.source
    var isMeasuring by remember { mutableStateOf(false) }
    var isDenied by remember { mutableStateOf(false) }
    fun show() {
        model.locations.here?.let { return onFound(it) }
        if (isMeasuring) return
        isMeasuring = true
        scope.launch {
            try {
                model.locations.measure()?.let(onFound)
            } finally {
                isMeasuring = false
            }
        }
    }
    val request = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        if (source.access == LocationSource.Access.None) isDenied = true else show()
    }
    SmallFloatingActionButton({
        if (source.access == LocationSource.Access.None) request.launch(locationPermissions) else show()
    }) {
        if (isMeasuring) Progress(Modifier.size(24.dp))
        else Symbol(R.drawable.ic_my_location, label = stringResource(R.string.map_here))
    }
    if (isDenied) LocationDenied(R.string.map_denied) { isDenied = false }
}

/** Said once, at the map's first opening. */
@Composable
private fun PicturesNotice() {
    val context = LocalContext.current
    val asked = remember { context.getSharedPreferences("asked", Context.MODE_PRIVATE) }
    var wasRead by remember { mutableStateOf(asked.getBoolean("mapPictures", false)) }
    if (wasRead) return
    Surface(color = MaterialTheme.colorScheme.surfaceContainer) {
        Row(
            Modifier.fillMaxWidth().windowInsetsPadding(horizontalBars())
                .padding(start = 16.dp, end = 8.dp, top = 4.dp, bottom = 4.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                stringResource(R.string.map_server), Modifier.weight(1f),
                style = MaterialTheme.typography.bodyMedium)
            TextButton({
                asked.edit { putBoolean("mapPictures", true) }
                wasRead = true
            }) { Text(stringResource(R.string.ok)) }
        }
    }
}

/** A line as long as the round distance above it. */
@Composable
private fun Scale(camera: MapCamera) {
    val metresPerDp = camera.metresPerDp() ?: return
    val length = MapFrame.roundLength(metresPerDp * 96)
    Surface(
        shape = MaterialTheme.shapes.extraSmall, color = MaterialTheme.colorScheme.surface.copy(alpha = 0.85f),
        contentColor = MaterialTheme.colorScheme.onSurface,
    ) {
        Column(Modifier.padding(4.dp)) {
            Text(LocalResources.current.scale(length), style = MaterialTheme.typography.labelSmall)
            Box(Modifier.width((length / metresPerDp).dp).heightIn(min = 2.dp).background(LocalContentColor.current))
        }
    }
}

/** What the licences of the pictures ask for, always in sight. */
@Composable
private fun Credit() {
    val context = LocalContext.current
    val address = stringResource(R.string.map_credit_address)
    Surface(
        { context.open(Intent(Intent.ACTION_VIEW, address.toUri())) },
        shape = MaterialTheme.shapes.extraSmall, color = MaterialTheme.colorScheme.surface.copy(alpha = 0.85f),
        contentColor = MaterialTheme.colorScheme.onSurface,
    ) {
        Text(
            stringResource(R.string.map_credit), Modifier.padding(horizontal = 6.dp, vertical = 4.dp),
            style = MaterialTheme.typography.labelSmall)
    }
}

/** False when no app of the phone takes it. */
private fun Context.open(intent: Intent): Boolean = try {
    startActivity(intent)
    true
} catch (_: ActivityNotFoundException) {
    false
}

@Composable
private fun People(
    model: LocationMapModel, title: String, canShare: Boolean, pickedId: String?, modifier: Modifier,
    onPick: (MapPerson) -> Unit,
) {
    val context = LocalContext.current
    val here = model.locations.here
    val people = model.people.orEmpty()
    val bottom = WindowInsets.navigationBars.only(WindowInsetsSides.Bottom)
    LazyColumn(modifier.fillMaxWidth(), contentPadding = bottom.asPaddingValues()) {
        item { OwnShare(model.locations, model.groupId, title, canShare, model.isSharedElsewhere) }
        item { HorizontalDivider(Modifier.padding(vertical = 8.dp)) }
        items(people.filter { !it.isOwn }, key = { it.accountId }) { person ->
            val position = person.position
            val isPicked = person.accountId == pickedId && position != null
            Column(
                Modifier.fillMaxWidth()
                    .selectable(isPicked, enabled = position != null, role = Role.Button) { onPick(person) }
                    .padding(horizontal = 16.dp, vertical = 8.dp),
            ) {
                Row(
                    horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically,
                ) {
                    Box(Modifier.size(12.dp).background(
                        if (position != null) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.outlineVariant,
                        CircleShape))
                    Column(Modifier.weight(1f)) {
                        Text(person.name, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        Footnote(context.line(person, position?.let { here?.distanceTo(it) }))
                    }
                }
                if (isPicked) ButtonRow {
                    Footnote(
                        stringResource(
                            R.string.map_accuracy,
                            LocalResources.current.distance(position.accuracy.toDouble())),
                        Modifier.padding(start = 24.dp))
                    OutlinedButton({
                        if (!context.open(directions(position))) {
                            Toast.makeText(context, R.string.map_no_directions, Toast.LENGTH_LONG).show()
                        }
                    }) {
                        Symbol(R.drawable.ic_directions, Modifier.padding(end = 8.dp).size(18.dp))
                        Text(stringResource(R.string.map_directions))
                    }
                }
            }
        }
    }
}

/** For the phone's own maps app, which gets the position and no name. */
private fun directions(position: Position): Intent {
    val place = "%.6f,%.6f".format(Locale.ROOT, position.latitude, position.longitude)
    return Intent(Intent.ACTION_VIEW, "geo:$place?q=$place".toUri())
}
