package com.virtualsteering

import kotlin.math.abs
import kotlin.math.exp
import kotlin.math.sign

/** Pure maths of shooter camera aim (no Android classes; tested in android/test/AimMathTest.kt). */
object AimMath {
    /**
     * Smoothing is by elapsed time, not per call. These were fixed fractions (0.5 per touch event, 0.7 per sender tick),
     * which smoothed 2-4 times differently on 60 / 120 / 240 Hz touch screens and when the sender dropped to 60 Hz.
     * The time constants reproduce the old numbers at 120 Hz.
     */
    const val FINGER_TAU = 0.012f   // finger speed: 0.5 per event at 120 Hz
    const val OUTPUT_TAU = 0.0069f  // stick output: 0.7 per tick at 120 Hz

    /** Fraction of the way to the target after [dt] seconds. */
    fun alpha(dt: Float, tau: Float): Float = if (dt <= 0f) 0f else 1f - exp(-dt / tau)

    /** Gentle acceleration (expo) plus a floor [boost] so slow aim gets past the game's own dead zone. */
    fun curve(v: Float, expo: Float, boost: Float): Float {
        val a = abs(v).coerceAtMost(1f)
        if (a < 0.008f) return 0f
        val y = (1 - expo) * a + expo * a * a
        return sign(v) * (boost + (1 - boost) * y).coerceAtMost(1f)
    }
}
