package com.virtualsteering

import kotlin.math.abs
import kotlin.math.roundToInt

/**
 * Guided steering calibration, as a plain state machine (tests: android/test/CalibrationTest.kt).
 * The dialog feeds it the unfiltered angle (degrees from the centered hold) about 50 times a second and moves between steps:
 *   CENTER: hold still, measures natural hand jitter  ->  LEFT / RIGHT: turn as far as is comfortable  ->  (plane:
 *   FORWARD / BACK)  ->  DONE with a suggested range and dead zone.
 */
class Calibration(private val plane: Boolean) {
    enum class Step { CENTER, LEFT, RIGHT, FORWARD, BACK, DONE }

    var step = Step.CENTER; private set
    private val still = ArrayList<Float>()
    private var left = 0f; private var right = 0f; private var fwd = 0f; private var back = 0f
    private var pitchStill = ArrayList<Float>()

    /** [wheel] and [pitch]: degrees away from the hold the user centered in, + = right / + = top away. */
    fun feed(wheel: Float, pitch: Float) {
        when (step) {
            Step.CENTER -> { still += wheel; pitchStill += pitch }
            Step.LEFT -> left = minOf(left, wheel)
            Step.RIGHT -> right = maxOf(right, wheel)
            Step.FORWARD -> fwd = maxOf(fwd, pitch)
            Step.BACK -> back = minOf(back, pitch)
            Step.DONE -> {}
        }
    }

    val samples get() = still.size
    /** How far the current step has been pushed, in degrees (for the live readout). */
    val reached get() = when (step) { Step.LEFT -> -left; Step.RIGHT -> right; Step.FORWARD -> fwd; Step.BACK -> -back; else -> 0f }

    /** Moves on. False (and stays) if the step has too little data to mean anything. */
    fun next(): Boolean {
        val ok = when (step) {
            Step.CENTER -> still.size >= MIN_STILL
            Step.LEFT -> -left >= MIN_TURN
            Step.RIGHT -> right >= MIN_TURN
            Step.FORWARD -> fwd >= MIN_TURN
            Step.BACK -> -back >= MIN_TURN
            Step.DONE -> true
        }
        if (!ok) return false
        step = when (step) {
            Step.CENTER -> Step.LEFT
            Step.LEFT -> Step.RIGHT
            Step.RIGHT -> if (plane) Step.FORWARD else Step.DONE
            Step.FORWARD -> Step.BACK
            else -> Step.DONE
        }
        return true
    }

    class Result(val jitterDeg: Float, val range: Float, val pitchRange: Float?, val deadzone: Float)

    /** Valid once [step] is DONE. */
    fun result(): Result {
        val j = jitter(still)
        // Full lock at about 85% of the smaller comfortable turn (the two sides are rarely equal): reachable without strain.
        val reach = minOf(-left, right)
        val range = (reach * 0.85f).coerceIn(MIN_RANGE, MAX_RANGE).roundToInt().toFloat()
        val pr = if (plane) (minOf(fwd, -back) * 0.85f).coerceIn(MIN_RANGE, MAX_RANGE).roundToInt().toFloat() else null
        // The dead zone must swallow the hand's own shake (twice its typical size) but never get in the way: at most 15%.
        val dz = ((2f * j) / range).coerceIn(0f, 0.15f)
        return Result(j, range, pr, (dz * 100).roundToInt() / 100f)
    }

    companion object {
        const val MIN_STILL = 60       // about 1.2 s at 50 Hz
        const val MIN_TURN = 15f       // less than this is not a deliberate turn
        const val MIN_RANGE = 20f
        const val MAX_RANGE = 180f

        /** Typical size of the shake: the 90th percentile of the distance from the median. */
        fun jitter(v: List<Float>): Float {
            if (v.size < 2) return 0f
            val sorted = v.sorted()
            val med = sorted[sorted.size / 2]
            val dev = v.map { abs(it - med) }.sorted()
            return dev[((dev.size - 1) * 0.9f).toInt()]
        }
    }
}
