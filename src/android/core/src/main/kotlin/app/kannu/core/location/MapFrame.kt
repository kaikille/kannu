package app.kannu.core.location

import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.atan
import kotlin.math.cos
import kotlin.math.exp
import kotlin.math.floor
import kotlin.math.ln
import kotlin.math.log10
import kotlin.math.log2
import kotlin.math.pow
import kotlin.math.tan

/** Which part of the map shows, by its middle in degrees and the zoom of a world 512 wide at zoom 0. */
data class MapFrame(val latitude: Double, val longitude: Double, val zoom: Double) {
    // Never where, which a log would keep.
    override fun toString(): String = "MapFrame"

    companion object {
        /** A few streets, so that a person alone does not open the map on their front door. */
        const val CLOSEST = 15.0
        private const val WORLD = 512.0

        /** Around the equator, by the radius that web maps count with, in metres. */
        private const val EQUATOR = 2 * PI * 6_378_137

        /**
         * Shows all of [positions] in a window that wide and high, as close as [CLOSEST] at most. The widest
         * stretch of longitude with nobody in it stays outside, also where that puts the date line inside.
         * Null without a position or without a window.
         */
        fun around(positions: List<Position>, width: Double, height: Double): MapFrame? {
            if (positions.isEmpty() || width <= 0 || height <= 0) return null
            val xs = positions.map { (it.longitude + 180) / 360 }.sorted()
            val gaps = xs.indices.map { i -> if (i + 1 < xs.size) xs[i + 1] - xs[i] else xs[0] + 1 - xs[i] }
            val widest = gaps.indices.maxBy { gaps[it] }
            val left = xs[(widest + 1) % xs.size]
            val wide = 1 - gaps[widest]
            val ys = positions.map { y(it.latitude) }
            val high = ys.max() - ys.min()
            val zoom = log2(minOf(
                if (wide > 0) width / (WORLD * wide) else Double.MAX_VALUE,
                if (high > 0) height / (WORLD * high) else Double.MAX_VALUE))
            val middle = left + wide / 2
            return MapFrame(
                latitude((ys.max() + ys.min()) / 2), (middle - floor(middle)) * 360 - 180,
                zoom.coerceIn(0.0, CLOSEST))
        }

        /**
         * What so much of the window, free of everything over it, leaves for the people once their names and
         * a margin are off: a third in a low one, and always something, since a map of nothing stays away.
         */
        fun room(free: Float): Double = maxOf(free - 2 * MARGIN, free / 3, LEAST).toDouble()

        private const val MARGIN = 48f
        private const val LEAST = 24f

        private const val HIGHEST = 85.0511

        private fun y(latitude: Double): Double {
            val angle = latitude.coerceIn(-HIGHEST, HIGHEST) * PI / 180
            return (1 - ln(tan(angle) + 1 / cos(angle)) / PI) / 2
        }

        private fun latitude(y: Double): Double = (2 * atan(exp(PI * (1 - 2 * y))) - PI / 2) * 180 / PI

        /** How many metres one unit of the window is there, which is 512 for the whole world at zoom 0. */
        fun metresPerUnit(latitude: Double, zoom: Double): Double =
            EQUATOR * cos(latitude * PI / 180) / (WORLD * 2.0.pow(zoom))

        /** The longest of 1, 2, 5, 10, 20 metres and so on that is no longer than that. */
        fun roundLength(metres: Double): Long {
            val power = 10.0.pow(floor(log10(maxOf(metres, 1.0))))
            return (listOf(5, 2, 1).first { it * power <= maxOf(metres, 1.0) } * power).toLong()
        }

        /** The longitude of the copy of a place that is the nearest to the middle of the window. */
        fun nearest(longitude: Double, middle: Double): Double {
            var nearest = longitude
            while (abs(nearest - middle) > 180) nearest += if (nearest < middle) 360 else -360
            return nearest
        }
    }
}
