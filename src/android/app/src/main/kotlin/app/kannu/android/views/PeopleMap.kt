package app.kannu.android.views

import android.content.Context
import android.os.Handler
import android.os.Looper
import android.view.ViewGroup
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.Layout
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.compose.ui.zIndex
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import app.kannu.android.R
import app.kannu.core.location.MapFrame
import app.kannu.core.location.Position
import kotlin.math.roundToInt
import org.maplibre.android.camera.CameraPosition
import org.maplibre.android.camera.CameraUpdateFactory
import org.maplibre.android.geometry.LatLng
import org.maplibre.android.maps.MapLibreMap
import org.maplibre.android.maps.MapLibreMapOptions
import org.maplibre.android.maps.MapView
import org.maplibre.android.maps.Style
import org.maplibre.android.tile.TileOperation

/** Someone on the map. */
data class Mark(val id: String, val name: String, val isOwn: Boolean, val position: Position)

/** The part of the window that nothing covers, in its pixels from each edge. */
data class MapEdges(val left: Int, val top: Int, val right: Int, val bottom: Int)

/** Where the map looks, for what is drawn over it. It fetches nothing before [PeopleMap] shows it. */
@Stable
class MapCamera {
    private var map: MapLibreMap? by mutableStateOf(null)

    /** Rises with each move, so that whoever read a place reads it again. */
    private var moves by mutableIntStateOf(0)

    /** Whether the map goes on showing everyone, until the person moves it. */
    var isShowingEveryone by mutableStateOf(true)
        private set

    /** Whether no picture comes. */
    var isFailing by mutableStateOf(false)
        internal set

    internal fun connect(map: MapLibreMap) {
        map.addOnCameraMoveListener { moves += 1 }
        map.addOnCameraIdleListener { moves += 1 }
        map.addOnCameraMoveStartedListener {
            if (it == MapLibreMap.OnCameraMoveStartedListener.REASON_API_GESTURE) isShowingEveryone = false
        }
        this.map = map
        moves += 1
    }

    internal fun disconnect() {
        map = null
    }

    internal fun setStyle(json: String) {
        map?.setStyle(Style.Builder().fromJson(json))
    }

    internal val isReady: Boolean get() = map != null

    fun showEveryone() {
        isShowingEveryone = true
    }

    internal fun show(frame: MapFrame, edges: MapEdges, isMoving: Boolean) {
        val map = map ?: return
        val update = CameraUpdateFactory.newCameraPosition(frame.camera(edges))
        if (isMoving) map.easeCamera(update, MOVE_MILLISECONDS) else map.moveCamera(update)
        moves += 1
    }

    /** Goes to one place, no farther off than a few streets. */
    fun show(position: Position, edges: MapEdges) {
        val zoom = maxOf(map?.cameraPosition?.zoom ?: return, MapFrame.CLOSEST)
        isShowingEveryone = false
        show(MapFrame(position.latitude, position.longitude, zoom), edges, isMoving = true)
    }

    /** Where it lies in the map's own pixels, at the copy of the world nearest to the middle. */
    fun place(position: Position): Offset? {
        moves
        val map = map ?: return null
        val middle = map.cameraPosition.target?.longitude ?: return null
        val place = map.projection.toScreenLocation(
            LatLng(position.latitude, MapFrame.nearest(position.longitude, middle)))
        return Offset(place.x, place.y)
    }

    /** How many metres one dp is, there or in the middle of the map. */
    fun metresPerDp(latitude: Double? = null): Double? {
        moves
        val camera = map?.cameraPosition ?: return null
        return MapFrame.metresPerUnit(latitude ?: camera.target?.latitude ?: return null, camera.zoom)
    }

    private companion object {
        const val MOVE_MILLISECONDS = 400
    }
}

private fun MapFrame.camera(edges: MapEdges): CameraPosition = CameraPosition.Builder()
    .target(LatLng(latitude, longitude)).zoom(zoom)
    .padding(edges.left.toDouble(), edges.top.toDouble(), edges.right.toDouble(), edges.bottom.toDouble()).build()

/**
 * The map with [marks] on it, which are Kannu's own drawing: MapLibre would ask the pictures' server for the
 * letters of each name. There has to be one at least, or there is nothing to show the map of.
 */
@Composable
fun PeopleMap(
    camera: MapCamera, marks: List<Mark>, pickedId: String?, edges: MapEdges, modifier: Modifier = Modifier,
    onPick: (String?) -> Unit,
) = Box(modifier.clipToBounds()) {
    val density = LocalDensity.current.density
    var width by remember { mutableIntStateOf(0) }
    var height by remember { mutableIntStateOf(0) }
    val frame = MapFrame.around(
        marks.map { it.position }, if (width == 0) 0.0 else MapFrame.room((width - edges.left - edges.right) / density),
        if (height == 0) 0.0 else MapFrame.room((height - edges.top - edges.bottom) / density))
    val label = stringResource(R.string.map)
    Layout(
        {
            if (frame != null) Pictures(camera, frame, edges, onPick = { onPick(null) })
        },
        Modifier.fillMaxSize().semantics { contentDescription = label },
    ) { parts, constraints ->
        width = constraints.maxWidth
        height = constraints.maxHeight
        val placed = parts.map { it.measure(constraints) }
        layout(width, height) { placed.forEach { it.place(0, 0) } }
    }
    var wasShown by remember { mutableStateOf(false) }
    LaunchedEffect(frame, edges, camera.isShowingEveryone, camera.isReady) {
        if (frame == null || !camera.isReady || !camera.isShowingEveryone) return@LaunchedEffect
        camera.show(frame, edges, isMoving = wasShown)
        wasShown = true
    }
    marks.find { it.id == pickedId }?.let { Accuracy(camera, it.position) }
    Marks(camera, marks, pickedId, onPick)
}

@Composable
private fun Pictures(camera: MapCamera, first: MapFrame, edges: MapEdges, onPick: () -> Unit) {
    val context = LocalContext.current
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    val isDark = isSystemInDarkTheme()
    val view = remember { makeView(context, first, edges, camera) }
    DisposableEffect(view, lifecycle) {
        val observer = LifecycleEventObserver { _, event ->
            when (event) {
                Lifecycle.Event.ON_START -> view.onStart()
                Lifecycle.Event.ON_RESUME -> view.onResume()
                Lifecycle.Event.ON_PAUSE -> view.onPause()
                Lifecycle.Event.ON_STOP -> view.onStop()
                else -> {}
            }
        }
        lifecycle.addObserver(observer)
        onDispose {
            lifecycle.removeObserver(observer)
            if (lifecycle.currentState.isAtLeast(Lifecycle.State.RESUMED)) view.onPause()
            if (lifecycle.currentState.isAtLeast(Lifecycle.State.STARTED)) view.onStop()
            camera.disconnect()
            view.onDestroy()
        }
    }
    LaunchedEffect(camera.isReady, isDark) {
        if (!camera.isReady) return@LaunchedEffect
        camera.setStyle(MapPictures.style(context, isDark))
    }
    AndroidView({ view }, Modifier.fillMaxSize()) {
        it.getMapAsync { map ->
            if (!camera.isReady) camera.connect(map)
        }
        it.tag = onPick
    }
}

/** How long the map waits for its first picture before it says that none comes. */
private const val PATIENCE_MILLISECONDS = 10_000L

private fun makeView(context: Context, first: MapFrame, edges: MapEdges, camera: MapCamera): MapView {
    MapPictures.prepare(context)
    val options = MapLibreMapOptions.createFromAttributes(context)
        // Drawn into the window like the rest, so that the sheet and the names stay in step with it.
        .textureMode(true)
        .camera(first.camera(edges))
        .compassEnabled(false).logoEnabled(false).attributionEnabled(false)
        .rotateGesturesEnabled(false).tiltGesturesEnabled(false)
    val view = MapView(context, options)
    view.layoutParams = ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT)
    view.onCreate(null)
    val main = Handler(Looper.getMainLooper())
    camera.isFailing = false
    val giveUp = Runnable { camera.isFailing = true }
    main.postDelayed(giveUp, PATIENCE_MILLISECONDS)
    // It tells this from a thread of its own.
    view.addOnTileActionListener { action, _, _, _, _, _, _ ->
        if (action == TileOperation.EndParse || action == TileOperation.Error) main.post {
            main.removeCallbacks(giveUp)
            camera.isFailing = action == TileOperation.Error
        }
    }
    view.getMapAsync { map ->
        map.addOnMapClickListener {
            @Suppress("UNCHECKED_CAST")
            (view.tag as? () -> Unit)?.invoke()
            true
        }
    }
    return view
}

@Composable
private fun Accuracy(camera: MapCamera, position: Position) {
    val color = MaterialTheme.colorScheme.primary
    Canvas(Modifier.fillMaxSize()) {
        val place = camera.place(position) ?: return@Canvas
        val reach = position.accuracy / (camera.metresPerDp(position.latitude) ?: return@Canvas)
        val radius = reach.toFloat().dp.toPx()
        drawCircle(color.copy(alpha = 0.2f), radius, place)
        drawCircle(color, radius, place, style = Stroke(1.dp.toPx()))
    }
}

/** The list says the same to TalkBack, in an order that makes sense there. */
@Composable
private fun Marks(camera: MapCamera, marks: List<Mark>, pickedId: String?, onPick: (String) -> Unit) = Layout(
    {
        for (mark in marks) Column(
            Modifier.zIndex(if (mark.id == pickedId) 1f else 0f)
                .pointerInput(mark.id) { detectTapGestures { onPick(mark.id) } }.padding(4.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            val colors = MaterialTheme.colorScheme
            Box(
                Modifier.size(DISC.dp).background(if (mark.isOwn) colors.tertiary else colors.primary, CircleShape)
                    .border(2.dp, Color.White, CircleShape))
            Surface(
                Modifier.padding(top = 2.dp).widthIn(max = 160.dp), RoundedCornerShape(4.dp),
                color = colors.surface.copy(alpha = 0.85f), contentColor = colors.onSurface,
            ) {
                Text(
                    if (mark.isOwn) stringResource(R.string.map_you) else mark.name,
                    Modifier.padding(horizontal = 6.dp), maxLines = 1, overflow = TextOverflow.Ellipsis,
                    fontWeight = if (mark.id == pickedId) FontWeight.Bold else null,
                    style = MaterialTheme.typography.labelLarge)
            }
        }
    },
    Modifier.fillMaxSize().clearAndSetSemantics {},
) { parts, constraints ->
    val placed = parts.map { it.measure(constraints.copy(minWidth = 0, minHeight = 0)) }
    layout(constraints.maxWidth, constraints.maxHeight) {
        placed.forEachIndexed { index, part ->
            val place = camera.place(marks[index].position) ?: return@forEachIndexed
            part.place(
                (place.x - part.width / 2f).roundToInt(), (place.y - (4 + DISC / 2f).dp.toPx()).roundToInt(),
                zIndex = if (marks[index].id == pickedId) 1f else 0f)
        }
    }
}

private const val DISC = 20
