package com.virtualsteering

import kotlin.math.abs
import kotlin.math.pow
import kotlin.math.sign

/** Pure shaping of aircraft inputs (no Android classes; tests: android/test/FlightMathTest.kt). Each axis is shaped on its own. */
object FlightMath {
    /**
     * Deadzone + response curve on a -1..1 value. [curveType] 0 = expo (soft center), 1 = linear, 2 = aggressive
     * (quick off center). Same formula the steering wheel always used, so existing settings keep their feel.
     */
    fun shape(x: Float, deadzone: Float, expo: Float, curveType: Int): Float {
        val c = x.coerceIn(-1f, 1f)
        val dz = deadzone.coerceIn(0f, 0.95f)
        if (abs(c) <= dz) return 0f
        val v = (abs(c) - dz) / (1f - dz)
        val y = when (curveType) {
            1 -> v
            2 -> 1f - (1f - v).toDouble().pow(1.6 + 1.4 * expo).toFloat()
            else -> (1f - expo) * v + expo * v * v * v
        }
        return sign(c) * y.coerceIn(0f, 1f)
    }

    /** Rudder pedals: a dead zone, then [sens] (1 = as before, 0.5 = half deflection for the same movement). */
    fun rudder(v: Float, sens: Float, deadzone: Float): Float {
        val c = v.coerceIn(-1f, 1f)
        val dz = deadzone.coerceIn(0f, 0.95f)
        if (abs(c) <= dz) return 0f
        return (sign(c) * (abs(c) - dz) / (1f - dz) * sens).coerceIn(-1f, 1f)
    }

    /** Throttle lever 0..1 with a response exponent: 1 = linear, above 1 = finer control at low power. */
    fun throttle(v: Float, curve: Float): Float = v.coerceIn(0f, 1f).toDouble().pow(curve.coerceIn(0.3f, 3f).toDouble()).toFloat()
}
