package app.kannu.android.views

import android.view.Window
import androidx.compose.foundation.AndroidExternalSurface
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.key
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.keepScreenOn
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import androidx.compose.ui.window.DialogWindowProvider
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import app.kannu.android.R
import app.kannu.core.viewmodels.VoiceRoomModel

/** The screen a device in the room shares, in the chat. */
@Composable
fun SharedScreen(voiceRoom: VoiceRoomModel, sharer: VoiceRoomModel.Participant, onFill: () -> Unit) =
    Screen(voiceRoom, sharer, stringResource(R.string.screen_fill), onFill)

/** The same screen on the whole display, with the system's bars away. */
@Composable
fun FullScreen(voiceRoom: VoiceRoomModel, sharer: VoiceRoomModel.Participant, onClose: () -> Unit) =
    Dialog(onClose, DialogProperties(usePlatformDefaultWidth = false, decorFitsSystemWindows = false)) {
        (LocalView.current.parent as? DialogWindowProvider)?.window?.let { WithoutSystemBars(it) }
        Screen(voiceRoom, sharer, stringResource(R.string.screen_close), onClose)
    }

@Composable
private fun WithoutSystemBars(window: Window) = DisposableEffect(window) {
    val bars = WindowCompat.getInsetsController(window, window.decorView)
    bars.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
    bars.hide(WindowInsetsCompat.Type.systemBars())
    onDispose {}
}

/** The picture fitted into the space it gets, black around it. */
@Composable
private fun Screen(
    voiceRoom: VoiceRoomModel, sharer: VoiceRoomModel.Participant, action: String, onClick: () -> Unit,
) {
    val size = sharer.screen ?: return
    val label = stringResource(R.string.screen_of, sharer.displayName)
    BoxWithConstraints(
        Modifier.fillMaxSize().background(Color.Black).keepScreenOn()
            .clickable(onClickLabel = action, onClick = onClick).onlyTaps()
            .semantics { contentDescription = label },
        contentAlignment = Alignment.Center,
    ) {
        // With no height aspectRatio would keep the width and let the picture stand out.
        if (maxHeight > 0.dp) key(sharer.id) {
            // Android scales the picture to the view, so only a picture of another size changes the surface.
            AndroidExternalSurface(
                Modifier.aspectRatio(size.width.toFloat() / size.height),
                surfaceSize = IntSize(size.width, size.height),
            ) {
                onSurface { surface, _, _ ->
                    val drawing = voiceRoom.show(sharer.id, surface)
                    surface.onChanged { _, _ -> drawing.redraw() }
                    surface.onDestroyed { drawing.close() }
                }
            }
        }
    }
}

/** Keeps the end of a drag or a pinch from [clickable], which takes any finger that lifts for a tap. */
private fun Modifier.onlyTaps() = pointerInput(Unit) {
    awaitEachGesture {
        val down = awaitFirstDown(requireUnconsumed = false)
        do {
            val changes = awaitPointerEvent().changes
            val isTap = changes.size == 1 &&
                (changes[0].position - down.position).getDistance() <= viewConfiguration.touchSlop
            if (!isTap) changes.forEach { it.consume() }
        } while (changes.any { it.pressed })
    }
}
