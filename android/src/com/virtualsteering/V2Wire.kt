package com.virtualsteering

import java.io.ByteArrayOutputStream

/**
 * Protocol v2 (SPEC-v2.md). INPUT stays the v1 24-byte packet; everything else is framed:
 * 'V''M' | type | flags | length u16 | msgSeq u16 | payload | crc16 (CCITT-FALSE).
 */
object V2 {
    const val HELLO = 0x01
    const val FEEDBACK2 = 0x02
    const val TELEMETRY = 0x03
    const val PROFILE = 0x04
    const val PROFILE_ACK = 0x05
    const val SETTINGS = 0x06
    const val HEARTBEAT = 0x07
    const val SHOT_REQUEST = 0x08
    const val SHOT_INFO = 0x09
    const val SHOT_DATA = 0x0A
    const val SHOT_NEED = 0x0B
    const val KEYS = 0x0C
    const val PRESS_COUNTS = 0x0D
    const val HEAD_POSE = 0x0F

    const val CAP_FEEDBACK2 = 1 shl 0
    const val CAP_TELEMETRY = 1 shl 1
    const val CAP_PROFILE = 1 shl 2
    const val CAP_HEARTBEAT = 1 shl 4
    const val CAP_SCREENSHOT = 1 shl 5
    const val CAP_SHOOTER = 1 shl 6
    const val CAP_KEYS = 1 shl 7
    const val CAP_PRESS_COUNTS = 1 shl 8
    const val CAP_AUTH = 1 shl 9
    const val CAP_HEAD_TRACKING = 1 shl 10
    const val SIGNED_INPUT = 0x0E
    const val PHONE_CAPS = CAP_FEEDBACK2 or CAP_TELEMETRY or CAP_PROFILE or CAP_HEARTBEAT or CAP_SCREENSHOT or CAP_SHOOTER or CAP_KEYS or CAP_PRESS_COUNTS or CAP_AUTH or CAP_HEAD_TRACKING
    const val APP_VERSION = "1.3.8"
    const val MAX_PAYLOAD = 1024
    const val OVERHEAD = 10

    fun crc16(d: ByteArray, off: Int, len: Int): Int {
        var c = 0xFFFF
        for (i in off until off + len) {
            c = c xor ((d[i].toInt() and 0xFF) shl 8)
            repeat(8) { c = if (c and 0x8000 != 0) ((c shl 1) xor 0x1021) and 0xFFFF else (c shl 1) and 0xFFFF }
        }
        return c
    }

    private var seq = 0
    /** A frame with the next message sequence number (the normal way to send). */
    @Synchronized fun frame(type: Int, payload: ByteArray, flags: Int = 0): ByteArray {
        val f = frameWithSeq(type, seq, payload, flags)
        seq = (seq + 1) and 0xFFFF
        return f
    }

    /** A frame with an explicit sequence number (tests and shared vectors). */
    fun frameWithSeq(type: Int, seq: Int, payload: ByteArray, flags: Int = 0): ByteArray {
        require(payload.size <= MAX_PAYLOAD) { "Protocol v2 payload exceeds $MAX_PAYLOAD bytes" }
        val f = ByteArray(payload.size + 10)
        f[0] = 0x56; f[1] = 0x4D; f[2] = type.toByte(); f[3] = flags.toByte()
        f[4] = payload.size.toByte(); f[5] = (payload.size shr 8).toByte()
        f[6] = seq.toByte(); f[7] = (seq shr 8).toByte()
        System.arraycopy(payload, 0, f, 8, payload.size)
        val c = crc16(f, 0, 8 + payload.size)
        f[8 + payload.size] = c.toByte(); f[9 + payload.size] = (c shr 8).toByte()
        return f
    }

    enum class ParseStatus { OK, NEED_MORE, BAD }

    /** Result of looking at the bytes at [off]. For OK: [used] bytes make one message; for BAD the caller skips one byte. */
    class Parsed(val status: ParseStatus, val type: Int = 0, val flags: Int = 0, val seq: Int = 0, val payloadOff: Int = 0, val length: Int = 0) {
        val used get() = length + OVERHEAD
    }

    /**
     * One framed message at [off] in [d] (n bytes available). Same rules as pc/src/net/ProtocolV2.h parse(); both are checked
     * against protocol/vectors.txt. NEED_MORE: wait for more bytes. BAD: not a valid frame here (wrong magic, length over
     * [MAX_PAYLOAD], or a CRC mismatch); skip one byte and look for the next 'V''M'.
     */
    fun parse(d: ByteArray, off: Int, n: Int): Parsed {
        if (n < 8) return Parsed(ParseStatus.NEED_MORE)
        if (d[off] != 0x56.toByte() || d[off + 1] != 0x4D.toByte()) return Parsed(ParseStatus.BAD)
        val len = (d[off + 4].toInt() and 0xFF) or ((d[off + 5].toInt() and 0xFF) shl 8)
        if (len > MAX_PAYLOAD) return Parsed(ParseStatus.BAD)
        if (n < len + OVERHEAD) return Parsed(ParseStatus.NEED_MORE)
        val crc = (d[off + 8 + len].toInt() and 0xFF) or ((d[off + 9 + len].toInt() and 0xFF) shl 8)
        if (crc16(d, off, 8 + len) != crc) return Parsed(ParseStatus.BAD)
        return Parsed(ParseStatus.OK, d[off + 2].toInt() and 0xFF, d[off + 3].toInt() and 0xFF,
            (d[off + 6].toInt() and 0xFF) or ((d[off + 7].toInt() and 0xFF) shl 8), off + 8, len)
    }

    class Writer {
        private val b = ByteArrayOutputStream()
        fun u8(v: Int) = apply { b.write(v and 0xFF) }
        fun u16(v: Int) = apply { u8(v); u8(v shr 8) }
        fun u32(v: Int) = apply { u16(v); u16(v ushr 16) }
        fun f32(v: Float) = u32(java.lang.Float.floatToIntBits(v))
        fun str(s: String) = apply { val d = s.toByteArray().let { if (it.size > 255) it.copyOf(255) else it }; u8(d.size); b.write(d) }
        fun bytes(): ByteArray = b.toByteArray()
    }

    class Reader(private val d: ByteArray, private var i: Int, private val end: Int) {
        var ok = true; private set
        fun u8(): Int { if (i >= end) { ok = false; return 0 }; return d[i++].toInt() and 0xFF }
        fun u16() = u8() or (u8() shl 8)
        fun u32() = u16() or (u16() shl 16)
        fun i8() = u8().toByte().toInt()
        fun f32() = Float.fromBits(u32())
        fun str(): String { val n = u8(); if (i + n > end) { ok = false; return "" }; return String(d, i, n).also { i += n } }
        /** Copy of the unread bytes. */
        /** Bytes not read yet (for optional trailing fields). */
        fun left(): Int = end - i
        fun rest(): ByteArray = d.copyOfRange(i, end).also { i = end }
    }
}
