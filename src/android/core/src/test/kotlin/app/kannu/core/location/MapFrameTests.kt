package app.kannu.core.location

import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.pow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class MapFrameTests {
    private fun at(latitude: Double, longitude: Double) = Position(latitude, longitude, 10, 0)
    private fun around(vararg positions: Position) =
        checkNotNull(MapFrame.around(positions.toList(), width = 300.0, height = 400.0))

    @Test fun nobodyAndNoWindowHaveNoFrame() {
        assertNull(MapFrame.around(emptyList(), 300.0, 400.0))
        assertNull(MapFrame.around(listOf(at(1.0, 2.0)), 0.0, 400.0))
        assertNull(MapFrame.around(listOf(at(1.0, 2.0)), 300.0, -1.0))
        assertNotNull(MapFrame.around(listOf(at(1.0, 2.0)), 300.0, 400.0))
    }

    @Test fun onePersonShowsWithAFewStreets() {
        val frame = around(at(60.17, 24.94))
        assertEquals(60.17, frame.latitude, 1e-9)
        assertEquals(24.94, frame.longitude, 1e-9)
        assertEquals(MapFrame.CLOSEST, frame.zoom, 0.0)
        assertEquals("two side by side too", MapFrame.CLOSEST, around(at(60.17, 24.94), at(60.17, 24.9401)).zoom, 0.0)
    }

    @Test fun peopleApartJustFit() {
        // 1.40625 degrees are 512 wide at zoom 8, so 300 at 8 less log2(512 / 300).
        val wide = around(at(0.0, 10.0), at(0.0, 11.40625))
        assertEquals(300.0, 1.40625 / 360 * 512 * 2.0.pow(wide.zoom), 1e-6)
        assertEquals(10.703125, wide.longitude, 1e-9)
        // Along the equator a degree is as high as it is wide.
        val high = around(at(-0.5, 10.0), at(0.5, 10.0))
        assertEquals(400.0, 1.0 / 360 * 512 * 2.0.pow(high.zoom), 0.01)
        assertEquals(0.0, high.latitude, 1e-9)
    }

    @Test fun theMiddleIsThatOfTheMapAndNotOfTheDegrees() {
        assertTrue(around(at(0.0, 10.0), at(60.0, 10.0)).latitude > 30)
    }

    @Test fun theDateLineMayLieInside() {
        val frame = around(at(0.0, 179.0), at(0.0, -179.0))
        assertEquals(180.0, abs(frame.longitude), 1e-9)
        assertTrue(frame.zoom > 5)
        assertEquals(-178.0, around(at(0.0, 178.0), at(0.0, -174.0)).longitude, 1e-9)
    }

    @Test fun peopleAllOverTheWorldShowTheWorldAtLeast() {
        assertEquals(0.0, around(at(0.0, -170.0), at(0.0, -80.0), at(0.0, 10.0), at(0.0, 100.0)).zoom, 0.0)
        assertTrue(around(at(90.0, 0.0), at(-90.0, 0.0)).latitude.isFinite())
    }

    @Test fun aLowWindowStillHasRoomForThePeople() {
        assertEquals(204.0, MapFrame.room(300f), 0.0)
        assertEquals("a third where the margins would take more", 40.0, MapFrame.room(120f), 0.0)
        assertEquals(24.0, MapFrame.room(30f), 0.0)
        assertEquals("something even when all of it is covered", 24.0, MapFrame.room(-50f), 0.0)
    }

    @Test fun aLengthOnTheWindowIsWhatItIsOnTheGround() {
        val equator = 2 * PI * 6_378_137
        assertEquals(equator / 512, MapFrame.metresPerUnit(0.0, 0.0), 1e-6)
        assertEquals(equator / 512 / 8 / 2, MapFrame.metresPerUnit(60.0, 3.0), 1e-6)
    }

    @Test fun aScaleHasARoundLength() {
        assertEquals(
            listOf(1L, 1L, 2L, 5L, 10L, 100L, 200L, 500L, 20_000L),
            listOf(0.2, 1.9, 4.9, 9.9, 10.0, 199.0, 200.0, 999.0, 49_999.0).map(MapFrame::roundLength))
    }

    @Test fun aPlaceShowsAtItsNearestCopy() {
        assertEquals(181.0, MapFrame.nearest(-179.0, middle = 179.0), 1e-9)
        assertEquals(-181.0, MapFrame.nearest(179.0, middle = -179.0), 1e-9)
        assertEquals(24.0, MapFrame.nearest(24.0, middle = 25.0), 1e-9)
        assertEquals(384.0, MapFrame.nearest(24.0, middle = 400.0), 1e-9)
    }

    @Test fun aFrameNamesNoPlace() {
        assertEquals("MapFrame", around(at(60.17, 24.94)).toString())
    }
}
