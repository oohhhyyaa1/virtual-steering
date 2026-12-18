package com.virtualsteering

import java.nio.ByteBuffer
import java.nio.ByteOrder

/** 24-byte packet shared with the PC app. See PROTOCOL.md. */
object Protocol {
    const val DATA_PORT = 28777
    const val DISCOVERY_PORT = 28778
    const val PACKET_SIZE = 24
    const val SPP_UUID = "00001101-0000-1000-8000-00805F9B34FB"

    const val MODE_CAR = 0
    const val MODE_PLANE = 1
    /** Shooter: move stick, swipe aim, fire. Old PCs read it like car mode (aim up/down needs PC 1.3). */
    const val MODE_SHOOTER = 2

    // Button bits (Xbox 360 layout)
    const val A = 1 shl 0
    const val B = 1 shl 1
    const val X = 1 shl 2
    const val Y = 1 shl 3
    const val LB = 1 shl 4
    const val RB = 1 shl 5
    const val BACK = 1 shl 6
    const val START = 1 shl 7
    const val D_UP = 1 shl 8
    const val D_DOWN = 1 shl 9
    const val D_LEFT = 1 shl 10
    const val D_RIGHT = 1 shl 11
    const val L_THUMB = 1 shl 12
    const val R_THUMB = 1 shl 13
    // Phone-side only: a button that pulls a trigger. Sent as throttle / brake, never as a button bit.
    const val LT = 1 shl 16
    const val RT = 1 shl 17
    const val WIRE_BITS = 0xFFFF
}

/** Everything the phone sends, in normalized units. */
class ControlState {
    @Volatile var mode = Protocol.MODE_CAR
    @Volatile var steer = 0f     // -1..1, + = right
    @Volatile var pitch = 0f     // -1..1, + = top tilted away (push forward)
    @Volatile var rudder = 0f    // -1..1 (shooter: aim left/right)
    @Volatile var aimY = 0f      // -1..1, shooter only: aim up/down (right stick Y, + = up)
    @Volatile var throttle = 0f  // 0..1
    @Volatile var brake = 0f     // 0..1
    @Volatile var buttons = 0
}

class PacketEncoder {
    private val buf = ByteBuffer.allocate(Protocol.PACKET_SIZE).order(ByteOrder.LITTLE_ENDIAN)
    private var seq = 0
    /** One bit per button (14 = LT, 15 = RT in shooter mode) that flips with every press, so the PC notices taps
     *  whose packets all got lost and plays them anyway. */
    private var pressBits = 0
    private var wasDown = 0
    /** Running count of presses per button (mod 256), sent in PRESS_COUNTS to PCs that understand it. */
    private val pressCount = IntArray(16)
    private var countsChangedAt = 0L
    private var countsSentAt = 0L
    private var countsWasOn = false
    /** Seq of the packet encode() just built. */
    var lastSeq = 0
        private set

    fun encode(s: ControlState): ByteArray {
        fun axis(v: Float) = (v.coerceIn(-1f, 1f) * 32767f).toInt().toShort()
        fun pedal(v: Float) = (v.coerceIn(0f, 1f) * 65535f).toInt().toShort()  // stored as u16
        buf.clear()
        buf.putShort(0x5356)            // magic 'V','S'
        buf.put(1)                      // version
        buf.put(s.mode.toByte())
        lastSeq = seq
        buf.putShort(seq.toShort())
        seq = (seq + 1) and 0xFFFF
        buf.putShort(axis(s.steer))
        buf.putShort(axis(s.pitch))
        buf.putShort(axis(s.rudder))
        buf.putShort(pedal(s.throttle))
        buf.putShort(pedal(s.brake))
        buf.putInt(s.buttons)
        buf.putShort(axis(s.aimY))     // was reserved: old PCs ignore it
        val down = (s.buttons and 0x3FFF) or
            (if (s.mode == Protocol.MODE_SHOOTER) (if (s.brake > 0.5f) 1 shl 14 else 0) or (if (s.throttle > 0.5f) 1 shl 15 else 0) else 0)
        val rising = down and wasDown.inv()
        if (rising != 0) {
            for (i in 0 until 16) if (rising and (1 shl i) != 0) pressCount[i] = (pressCount[i] + 1) and 0xFF
            countsChangedAt = System.nanoTime()
        }
        pressBits = pressBits xor rising
        wasDown = down
        buf.putShort(pressBits.toShort())   // was reserved: old PCs ignore it
        return buf.array().copyOf()
    }

    /**
     * PRESS_COUNTS frame to send after the packet encode() just built, or null. Sent for 150 ms after each change
     * (UDP may drop one), when the PC first supports it, and once a second otherwise (so the PC can re-sync after a stall).
     */
    fun pressFrame(now: Long, enabled: Boolean): ByteArray? {
        if (!enabled) { countsWasOn = false; return null }
        val first = !countsWasOn
        countsWasOn = true
        val recent = now - countsChangedAt < 150_000_000L
        val due = now - countsSentAt >= (if (recent) 25_000_000L else 1_000_000_000L)
        if (!first && !due) return null
        countsSentAt = now
        val w = V2.Writer().u16(lastSeq).u8(16)
        for (c in pressCount) w.u8(c)
        return V2.frame(V2.PRESS_COUNTS, w.bytes())
    }
}
