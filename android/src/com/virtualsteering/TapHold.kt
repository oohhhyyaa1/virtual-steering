package com.virtualsteering

/** Keeps every button down for at least [minNs]: some games miss a press shorter than one or two of their frames. */
class TapHold(private val minNs: Long) {
    private val since = LongArray(32)
    private var last = 0

    fun hold(bits: Int, now: Long): Int {
        var out = bits
        for (i in 0 until 32) {
            val b = 1 shl i
            if (bits and b != 0) { if (last and b == 0) since[i] = now }
            else if (last and b != 0 && now - since[i] < minNs) out = out or b
        }
        last = out
        return out
    }
}
