package com.virtualsteering

import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.exp
import kotlin.math.sqrt

/**
 * The pure maths behind [Tilt], with no Android classes so it runs in plain unit tests (android/test/TiltMathTest.kt).
 * Display rotation uses Android's Surface constants: 0, 1 = ROTATION_90, 2 = ROTATION_180, 3 = ROTATION_270.
 */
object TiltMath {
    /** Gravity ("up" in phone coordinates) turned into screen axes (x right, y up) for the landscape direction in use. */
    fun screenX(g0: Float, g1: Float, rot: Int) = when (rot) { 1 -> -g1; 2 -> -g0; 3 -> g1; else -> g0 }
    fun screenY(g0: Float, g1: Float, rot: Int) = when (rot) { 1 -> g0; 2 -> -g1; 3 -> -g0; else -> g1 }

    /** Steering-wheel angle in degrees: + = turned clockwise ("up" moves toward screen-left as you turn clockwise). */
    fun wheelDeg(sx: Float, sy: Float): Float = Math.toDegrees(atan2(-sx.toDouble(), sy.toDouble())).toFloat()

    /** Top edge tilted away from the user = +, toward = -. [sz] is gravity along the screen normal. */
    fun pitchDeg(sx: Float, sy: Float, sz: Float): Float =
        Math.toDegrees(atan2(sz.toDouble(), sqrt((sx * sx + sy * sy).toDouble()))).toFloat()

    /** Shortest signed difference of two angles, in -180..180. */
    fun wrap(d: Float): Float {
        var v = d
        while (v > 180f) v -= 360f
        while (v < -180f) v += 360f
        return v
    }
}

/**
 * First-order low-pass whose smoothing depends on elapsed TIME, not on how many samples arrived. The raw accelerometer
 * fallback used a fixed 0.2 per sample, so a phone reporting 50 Hz smoothed four times slower than one reporting 200 Hz.
 */
class TimeLowPass(private val tauSeconds: Double) {
    private var ready = false
    private var t = 0L
    fun reset() { ready = false }
    /** Returns the new filtered value for [x] measured at [tNanos]; [prev] is the previous output. */
    fun step(prev: Float, x: Float, tNanos: Long): Float {
        if (!ready) { ready = true; t = tNanos; return x }
        val dt = ((tNanos - t) / 1e9).coerceIn(0.0, 0.2)
        t = tNanos
        return prev + (1 - exp(-dt / tauSeconds)).toFloat() * (x - prev)
    }
}

/** One-Euro filter (Casiez et al.): heavy smoothing when still, almost none when moving fast. Rate-independent (uses real dt). */
class OneEuro(var minCutoff: Double = 1.0, var beta: Double = 0.015, private val dCutoff: Double = 1.0) {
    private var x = 0.0
    private var dx = 0.0
    private var t = 0L
    private var ready = false

    fun reset() { ready = false }

    fun filter(value: Double, tNanos: Long): Double {
        if (!ready) { x = value; dx = 0.0; t = tNanos; ready = true; return value }
        val dt = ((tNanos - t) / 1e9).coerceIn(1e-4, 0.1)
        t = tNanos
        val rawDx = (value - x) / dt
        dx += alpha(dCutoff, dt) * (rawDx - dx)
        x += alpha(minCutoff + beta * abs(dx), dt) * (value - x)
        return x
    }

    /** Same, for an angle in degrees: never smooths "the long way round" across ±180°. */
    fun filterAngle(value: Double, tNanos: Long): Double {
        var v = value
        if (ready) { while (v - x > 180) v -= 360; while (v - x < -180) v += 360 }
        var out = filter(v, tNanos)
        while (out > 180) { out -= 360; x -= 360 }
        while (out < -180) { out += 360; x += 360 }
        return out
    }

    private fun alpha(cutoff: Double, dt: Double): Double {
        val tau = 1.0 / (2 * PI * cutoff)
        return 1.0 / (1.0 + tau / dt)
    }
}
