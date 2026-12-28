package app.kannu.core.location

import android.Manifest
import android.annotation.SuppressLint
import android.content.Context
import android.content.pm.PackageManager
import android.location.Location
import android.location.LocationManager
import android.os.Looper
import android.os.SystemClock
import androidx.core.content.ContextCompat
import androidx.core.location.LocationListenerCompat
import androidx.core.location.LocationManagerCompat
import kotlin.math.asin
import kotlin.math.ceil
import kotlin.math.cos
import kotlin.math.sin
import kotlin.math.sqrt
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Job
import kotlinx.coroutines.cancelChildren
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.joinAll
import kotlinx.coroutines.launch
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withTimeoutOrNull

/** Where this phone is. Tests use a fake. */
interface LocationSource {
    /** What the person allows Kannu. */
    enum class Access { None, Rough, Precise }

    val access: Access

    /** Whether the phone's own switch for location is on. */
    val isOn: Boolean

    /** Measures for [LIMIT] at most. Null when no position was found. */
    suspend fun measure(): Position?

    companion object {
        val LIMIT = 45.seconds

        /** How long the satellites alone may answer. */
        val HEAD_START = 10.seconds

        /** In metres. */
        const val GOOD_ACCURACY = 100L

        /** How old the last known position may be, in seconds. */
        const val MAX_AGE = 3600L

        /**
         * The satellites' answer, or the network's once they had their head start, when it is good. When the
         * time is up, whatever the network gave, and then [lastKnown].
         */
        internal suspend fun firstOf(
            satellites: suspend () -> Position?, network: suspend () -> Position?, lastKnown: () -> Position?,
            nowSeconds: Long,
        ): Position? = coroutineScope {
            val found = CompletableDeferred<Position?>()
            var byNetwork: Position? = null
            val headStart = launch { withTimeoutOrNull(HEAD_START) { found.await() } }
            val bySatellites: Job = launch { satellites()?.let(found::complete) }
            val searching = launch {
                byNetwork = network()
                val position = byNetwork ?: return@launch
                if (position.accuracy > GOOD_ACCURACY) return@launch
                launch { headStart.join(); found.complete(position) }
                launch { bySatellites.join(); found.complete(position) }
            }
            launch { joinAll(bySatellites, searching); found.complete(null) }
            val position = withTimeoutOrNull(LIMIT) { found.await() } ?: byNetwork
            coroutineContext.cancelChildren()
            position ?: lastKnown()?.takeIf { nowSeconds - it.measuredAt <= MAX_AGE }
        }
    }
}

/** How far apart two positions are, in metres, on a round earth: at most half a percent off. */
fun Position.distanceTo(other: Position): Double {
    val from = Math.toRadians(latitude)
    val to = Math.toRadians(other.latitude)
    val height = sin((to - from) / 2)
    val width = sin(Math.toRadians(other.longitude - longitude) / 2)
    val part = height * height + cos(from) * cos(to) * width * width
    return 2 * EARTH_RADIUS * asin(sqrt(part.coerceAtMost(1.0)))
}

private const val EARTH_RADIUS = 6_371_009.0

/** The system's own location service, satellites and network, without Google's. */
class SystemLocationSource(private val context: Context) : LocationSource {
    private val manager = context.getSystemService(LocationManager::class.java)

    override val access: LocationSource.Access
        get() = when {
            isGranted(Manifest.permission.ACCESS_FINE_LOCATION) -> LocationSource.Access.Precise
            isGranted(Manifest.permission.ACCESS_COARSE_LOCATION) -> LocationSource.Access.Rough
            else -> LocationSource.Access.None
        }
    override val isOn: Boolean get() = LocationManagerCompat.isLocationEnabled(manager)

    private fun isGranted(permission: String) =
        ContextCompat.checkSelfPermission(context, permission) == PackageManager.PERMISSION_GRANTED

    override suspend fun measure(): Position? = if (access == LocationSource.Access.None) null else
        LocationSource.firstOf(
            satellites = { ask(LocationManager.GPS_PROVIDER) }, network = { ask(LocationManager.NETWORK_PROVIDER) },
            lastKnown = {
                listOf(LocationManager.GPS_PROVIDER, LocationManager.NETWORK_PROVIDER)
                    .mapNotNull(::last).maxByOrNull { it.measuredAt }
            },
            nowSeconds = System.currentTimeMillis() / 1000)

    @SuppressLint("MissingPermission")
    private fun last(provider: String): Position? = attempt { manager.getLastKnownLocation(provider) }?.position

    @SuppressLint("MissingPermission")
    private suspend fun ask(provider: String): Position? = suspendCancellableCoroutine { continuation ->
        val listener = object : LocationListenerCompat {
            override fun onLocationChanged(location: Location) {
                val position = location.position ?: return
                manager.removeUpdates(this)
                if (continuation.isActive) continuation.resumeWith(Result.success(position))
            }
        }
        continuation.invokeOnCancellation { manager.removeUpdates(listener) }
        attempt { manager.requestLocationUpdates(provider, 0, 0f, listener, Looper.getMainLooper()) }
            ?: continuation.resumeWith(Result.success(null))
    }

    /** Null for a provider that this phone does not have, or that the rough permission does not open. */
    private fun <T : Any> attempt(body: () -> T?): T? = try {
        body()
    } catch (_: SecurityException) {
        null
    } catch (_: IllegalArgumentException) {
        null
    }

    /** Dated by this phone's clock, as the shares are, and not by the satellites'. */
    private val Location.position: Position?
        get() {
            val age = (SystemClock.elapsedRealtimeNanos() - elapsedRealtimeNanos).coerceAtLeast(0) / 1_000_000_000
            val metres = if (hasAccuracy()) ceil(accuracy.toDouble()).toLong() else return null
            return Position(latitude, longitude, metres, System.currentTimeMillis() / 1000 - age).takeIf { it.isSound }
        }
}
