package com.virtualsteering

import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.hypot
import kotlin.math.roundToInt

/** Radial weapon-wheel selection (pure Kotlin; tests: android/test/WheelMathTest.kt). */
object WheelMath {
    const val SLOTS = 8
    private const val HYSTERESIS_DEG = 6f   // how far past a slot's edge the finger must go before the slot changes

    /**
     * The slot under a finger [dx], [dy] pixels from the wheel center (screen axes, y down), numbered clockwise from east
     * (slot 0 = right, 2 = down, 4 = left, 6 = up) like the drawing. -1 if the finger is inside [minRadius]. [prev] is
     * the slot chosen before: it is kept until the finger is clearly inside another one, so a finger resting on a border
     * does not flicker between two slots (and does not buzz the haptic tick).
     */
    fun slot(dx: Float, dy: Float, minRadius: Float, prev: Int = -1): Int {
        if (hypot(dx, dy) < minRadius) return -1
        val width = 360f / SLOTS
        var ang = Math.toDegrees(atan2(dy.toDouble(), dx.toDouble())).toFloat()
        if (ang < 0) ang += 360f
        if (prev in 0 until SLOTS) {
            var d = abs(ang - prev * width)
            if (d > 180f) d = 360f - d
            if (d <= width / 2 + HYSTERESIS_DEG) return prev
        }
        return ((ang / width).roundToInt()) % SLOTS
    }
}
