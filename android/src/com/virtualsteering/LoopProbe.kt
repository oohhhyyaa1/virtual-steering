package com.virtualsteering

/**
 * Measures a real-time loop (the sender thread) without disturbing it: passes per second, how even the period is and
 * how long one pass takes. One writer thread calls [begin] / [end]; any thread reads [stats]. The sample arrays are
 * allocated once, so measuring adds no garbage to a loop that runs 120 times a second. Pure Kotlin; times are passed
 * in so tests can use synthetic clocks (android/test/LoopProbeTest.kt).
 */
/** The sender thread's probe, for the Steering Lab and logcat (tag VSPerf). Null while not connected. */
object Perf { @Volatile var sender: LoopProbe? = null }

class LoopProbe(private val capacity: Int = 1024) {
    class Stats(val hz: Float, val periodP99Ms: Float, val periodMaxMs: Float, val workMeanMs: Float, val workMaxMs: Float)

    private val period = FloatArray(capacity)
    private val work = FloatArray(capacity)
    private val scratch = FloatArray(capacity)
    private var np = 0
    private var nw = 0
    private var lastBegin = 0L
    private var beginAt = 0L
    private var windowStart = 0L
    private var haveLast = false
    @Volatile private var published = Stats(0f, 0f, 0f, 0f, 0f)

    fun begin(nowNs: Long = System.nanoTime()) {
        if (windowStart == 0L) windowStart = nowNs
        if (haveLast && np < capacity) period[np++] = (nowNs - lastBegin) / 1e6f
        lastBegin = nowNs; haveLast = true; beginAt = nowNs
    }

    fun end(nowNs: Long = System.nanoTime()) {
        if (nw < capacity) work[nw++] = (nowNs - beginAt) / 1e6f
        if (nowNs - windowStart >= 1_000_000_000L) publish(nowNs)
    }

    fun stats(): Stats = published

    private fun publish(nowNs: Long) {
        val secs = (nowNs - windowStart) / 1e9f
        var p99 = 0f; var pmax = 0f
        if (np > 0) {
            System.arraycopy(period, 0, scratch, 0, np)
            java.util.Arrays.sort(scratch, 0, np)
            p99 = scratch[minOf(np - 1, (np * 0.99f).toInt())]; pmax = scratch[np - 1]
        }
        var sum = 0f; var wmax = 0f
        for (i in 0 until nw) { sum += work[i]; if (work[i] > wmax) wmax = work[i] }
        published = Stats(if (secs > 0) nw / secs else 0f, p99, pmax, if (nw > 0) sum / nw else 0f, wmax)
        np = 0; nw = 0; windowStart = nowNs
    }
}
