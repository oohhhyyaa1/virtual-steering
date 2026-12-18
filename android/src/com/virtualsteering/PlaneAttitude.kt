package com.virtualsteering

import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.acos
import kotlin.math.asin
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.exp
import kotlin.math.sin
import kotlin.math.sqrt

/**
 * Turns the phone's orientation into aircraft bank and pitch, measured from the position it was centered in.
 *
 * A yoke is usually held leaning back, not upright like a steering wheel, so the wheel formula (the angle of "up" on
 * the screen) is wrong here: leaning back multiplies every small bank, and passing flat flips it over.
 *  - bank: how far one side of the phone is higher than the other. It can't drift, and leaning back raises the
 *    response only a little (at most 1.7 times; the wheel formula had no limit).
 *  - pitch: the turn around the phone's long side only. Banking, whether by turning the phone like a wheel or by
 *    dipping one side, doesn't count as pitch.
 * Matrices are row-major 3x3 in screen axes (x right, y up, z toward the user); rows are the world axes, the third is "up".
 */
class PlaneAttitude {
    var bankDeg = 0f; private set
    var pitchDeg = 0f; private set

    private val neutral = DoubleArray(9)
    private var ready = false
    private var bank0 = 0.0
    private var heading = 0.0          // how far the user has turned with the phone since centering (chair, sofa, drift)
    private val q = DoubleArray(9)

    fun center() { ready = false }

    /** [m]: current orientation, [dt]: seconds since the last one. */
    fun update(m: DoubleArray, dt: Double) {
        // Leaning back, the same wheel-like turn lifts the side less, but dipping a side does not: meet halfway.
        val gain = 1 / sqrt(sqrt((1 - m[8] * m[8]).coerceAtLeast(0.0)).coerceIn(0.35, 1.0))
        val bank = asin((-m[6]).coerceIn(-1.0, 1.0)) * gain
        if (!ready) {
            ready = true
            m.copyInto(neutral)
            bank0 = bank
            heading = 0.0
        }
        bankDeg = Math.toDegrees(bank - bank0).toFloat()

        // Heading is only clear while the wings are level; follow it then, so turning around never becomes pitch.
        for (i in 0..2) for (j in 0..2) q[i * 3 + j] = (0..2).sumOf { m[i * 3 + it] * neutral[j * 3 + it] }   // m * neutral^T
        if (abs(bank) < LEVEL) {
            val now = atan2(q[3] - q[1], q[0] + q[4])
            var d = now - heading
            while (d > PI) d -= 2 * PI
            while (d < -PI) d += 2 * PI
            heading += d * (1 - exp(-dt / 0.4))
        }

        // Turn since neutral, in the phone's own axes: (Rz(heading) * neutral)^T * m. Its x part is the pitch.
        val c = cos(heading); val s = sin(heading)
        fun n(row: Int, col: Int) = when (row) {
            0 -> c * neutral[col] - s * neutral[3 + col]
            1 -> s * neutral[col] + c * neutral[3 + col]
            else -> neutral[6 + col]
        }
        fun rel(i: Int, j: Int) = (0..2).sumOf { n(it, i) * m[it * 3 + j] }
        val angle = acos(((rel(0, 0) + rel(1, 1) + rel(2, 2) - 1) / 2).coerceIn(-1.0, 1.0))
        val k = if (angle < 1e-4) 0.5 else angle / (2 * sin(angle).coerceAtLeast(1e-6))
        pitchDeg = Math.toDegrees(-k * (rel(2, 1) - rel(1, 2))).toFloat()   // top edge away from you = +
    }

    private companion object { const val LEVEL = 0.12 }   // about 7 degrees
}
