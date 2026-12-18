package com.virtualsteering

import kotlin.math.abs
import kotlin.math.exp

/**
 * Smooths one analog pedal. A finger's contact size is a noisy stand-in for pressure, so a raw reading jumps around.
 *  - median of the last 3 readings: a single spike (finger rolling, palm touching the edge) never gets through;
 *  - smoothing by elapsed TIME, not per touch event (the old fixed 0.45 per event behaved differently on 60/120/240 Hz screens);
 *  - hysteresis: changes below [hysteresis] are ignored, so a resting finger gives a steady value instead of a flicker.
 * Pure Kotlin (tests: android/test/PedalMathTest.kt). Use one instance per pedal and call [reset] when the finger lifts.
 */
class PedalFilter(private val attackTau: Double = 0.014, private val releaseTau: Double = 0.014, private val hysteresis: Float = 0.015f) {
    private val last = FloatArray(3)
    private var n = 0
    private var out = 0f
    private var t = 0L

    fun reset() { n = 0 }

    /** [target] 0..1 from the finger, [tMs] its event time in milliseconds. Returns the pedal value 0..1. */
    fun update(target: Float, tMs: Long): Float {
        if (n == 0) { last[0] = target; n = 1; out = target; t = tMs; return out }
        if (n < 3) last[n++] = target else { last[0] = last[1]; last[1] = last[2]; last[2] = target }
        val med = median(last, n)
        val dt = ((tMs - t) / 1000.0).coerceIn(0.0, 0.1)
        t = tMs
        val tau = if (med > out) attackTau else releaseTau
        // Hysteresis: stay put while the target is within the dead band of the output (a resting finger's noise).
        // The ends are exempt, and snap to exactly 0 / 1, so letting go always means neutral.
        if (abs(med - out) >= hysteresis || med == 0f || med == 1f) out += (1 - exp(-dt / tau)).toFloat() * (med - out)
        if (med == 0f && out < 0.01f) out = 0f
        if (med == 1f && out > 0.99f) out = 1f
        return out.coerceIn(0f, 1f)
    }

    private fun median(a: FloatArray, count: Int): Float = when (count) {
        1 -> a[0]
        2 -> (a[0] + a[1]) / 2
        else -> maxOf(minOf(a[0], a[1]), minOf(maxOf(a[0], a[1]), a[2]))
    }
}
