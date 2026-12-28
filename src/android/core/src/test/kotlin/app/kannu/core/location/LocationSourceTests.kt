package app.kannu.core.location

import kotlin.time.Duration
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.delay
import kotlinx.coroutines.test.TestScope
import kotlinx.coroutines.test.currentTime
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

@OptIn(ExperimentalCoroutinesApi::class)
class LocationSourceTests {
    private val satellites = Position(1.0, 1.0, 8, START)
    private val network = Position(2.0, 2.0, 40, START)
    private val rough = Position(3.0, 3.0, 2000, START)
    private val known = Position(4.0, 4.0, 20, START - 600)

    private fun after(time: Duration, position: Position?): suspend () -> Position? = {
        delay(time)
        position
    }

    private val never: suspend () -> Position? = { awaitCancellation() }

    /** The answer, and after how many seconds it came. */
    private suspend fun TestScope.measured(
        satellites: suspend () -> Position?, network: suspend () -> Position?, lastKnown: Position? = null,
    ): Pair<Position?, Long> {
        val began = currentTime
        val position = LocationSource.firstOf(satellites, network, { lastKnown }, START)
        return position to (currentTime - began) / 1000
    }

    @Test fun theSatellitesHaveAHeadStart() = runTest {
        assertEquals(satellites to 9L, measured(after(9.seconds, satellites), after(1.seconds, network)))
        assertEquals(network to 10L, measured(after(11.seconds, satellites), after(1.seconds, network)))
        assertEquals(network to 20L, measured(never, after(20.seconds, network)))
    }

    @Test fun theNetworkAnswersAtOnceWhereThereAreNoSatellites() = runTest {
        assertEquals(network to 1L, measured(after(0.seconds, null), after(1.seconds, network)))
        assertEquals(satellites to 30L, measured(after(30.seconds, satellites), after(0.seconds, null)))
    }

    @Test fun aRoughAnswerOfTheNetworkWaitsForTheSatellites() = runTest {
        assertEquals(satellites to 40L, measured(after(40.seconds, satellites), after(1.seconds, rough)))
        assertEquals(rough to 45L, measured(never, after(1.seconds, rough), known))
        assertEquals("with no satellites it is all there is",
            rough to 1L, measured(after(0.seconds, null), after(1.seconds, rough), known))
    }

    @Test fun theLastKnownPositionStandsInForAnHour() = runTest {
        assertEquals(known to 45L, measured(never, never, known))
        assertEquals(known to 0L, measured(after(0.seconds, null), after(0.seconds, null), known))
        assertNull(measured(never, never, known.copy(measuredAt = START - 3601)).first)
        assertNull(measured(never, never).first)
    }

    @Test fun measuresHowFarApartTwoPositionsAre() {
        fun distance(from: Pair<Double, Double>, to: Pair<Double, Double>) =
            Position(from.first, from.second, 5, 0).distanceTo(Position(to.first, to.second, 5, 0))
        assertEquals(0.0, distance(10.0 to 20.0, 10.0 to 20.0), 0.0)
        assertEquals("a degree of latitude", 111_195.0, distance(0.0 to 0.0, 1.0 to 0.0), 1.0)
        assertEquals("a degree of longitude at 60 north", 55_597.0, distance(60.0 to 10.0, 60.0 to 11.0), 5.0)
        assertEquals("over the date line", 222_390.0, distance(0.0 to 179.0, 0.0 to -179.0), 2.0)
        assertEquals("to the other side", 20_015_115.0, distance(90.0 to 0.0, -90.0 to 0.0), 2.0)
    }
}
