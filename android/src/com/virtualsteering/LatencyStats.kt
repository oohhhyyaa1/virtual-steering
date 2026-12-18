package com.virtualsteering

/**
 * Round-trip times of the last [capacity] packets, for percentiles (pure Kotlin; tests: android/test/LatencyStatsTest.kt).
 * The average hides the stutter that matters for control: 99 packets at 15 ms and one at 300 ms average 18 ms, but the
 * 99th percentile shows the spike. Written by the feedback thread, read once a second by the sender: access is synchronized.
 */
class LatencyStats(private val capacity: Int = 512) {
    private val ring = FloatArray(capacity)
    private var n = 0
    private var next = 0

    @Synchronized fun record(ms: Float) { ring[next] = ms; next = (next + 1) % capacity; if (n < capacity) n++ }
    @Synchronized fun clear() { n = 0; next = 0 }
    @get:Synchronized val count get() = n

    /** [50th, 95th, 99th] percentile in whole ms, or null with fewer than 20 samples (too few to mean anything). */
    @Synchronized fun percentiles(): IntArray? {
        if (n < 20) return null
        val a = ring.copyOf(n).also { it.sort() }
        fun at(p: Double) = a[((n - 1) * p).toInt()].toInt().coerceIn(0, 0xFFFE)
        return intArrayOf(at(0.50), at(0.95), at(0.99))
    }
}

/** One word for the connection, shown next to the ping. Judged on the 95th percentile when known: that is what is felt. */
object LinkQuality {
    fun label(pingMs: Float, p95Ms: Int?): String {
        val v = p95Ms?.toFloat() ?: pingMs
        return when {
            v < 0f -> ""
            v < 40f -> "good"
            v < 80f -> "fair"
            else -> "poor"
        }
    }
}
