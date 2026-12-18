package com.virtualsteering

/**
 * Decides when the Wi-Fi sender drops from 120 to 60 packets a second (pure Kotlin; tests: android/test/SendRatePolicyTest.kt).
 *
 * It used to switch on a single smoothed ping above 60 ms, so one stall flipped it, and it waited 5 s to go back. Now it
 * judges the TAIL of the recent round trips (95th percentile of the last ~500, see [LatencyStats]) and needs the condition to
 * hold: slow for 1 s before it lowers the rate, fast for 5 s before it raises it again. A burst of a few slow packets cannot
 * move a 95th percentile of hundreds of samples, and a recovering link is not trusted until it has stayed good.
 */
class SendRatePolicy {
    var weak = false; private set
    private var since = NONE      // when the current opposite condition started, NONE = not running

    /** [p95Ms] from LatencyStats (null until enough samples), [pingMs] the smoothed ping as the fallback (-1 unknown). */
    fun update(nowNs: Long, pingMs: Float, p95Ms: Int?): Boolean {
        val v = p95Ms?.toFloat() ?: pingMs
        if (v < 0f) { since = NONE; return weak }                      // nothing measured: keep the current rate
        if (!weak) {
            if (v > ENTER_MS) { if (since == NONE) since = nowNs; if (nowNs - since >= ENTER_AFTER_NS) { weak = true; since = NONE } }
            else since = NONE
        } else {
            if (v < EXIT_MS) { if (since == NONE) since = nowNs; if (nowNs - since >= EXIT_AFTER_NS) { weak = false; since = NONE } }
            else since = NONE
        }
        return weak
    }

    companion object {
        private const val NONE = Long.MIN_VALUE
        const val ENTER_MS = 80f
        const val EXIT_MS = 50f
        const val ENTER_AFTER_NS = 1_000_000_000L
        const val EXIT_AFTER_NS = 5_000_000_000L
    }
}
