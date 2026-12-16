package com.virtualsteering

import java.io.ByteArrayOutputStream
import java.util.concurrent.ConcurrentLinkedQueue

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

    const val CAP_FEEDBACK2 = 1 shl 0
    const val CAP_PROFILE = 1 shl 2
    const val CAP_HEARTBEAT = 1 shl 4
    const val PHONE_CAPS = CAP_FEEDBACK2 or CAP_PROFILE or CAP_HEARTBEAT
    const val APP_VERSION = "2.0.0"
    const val MAX_PAYLOAD = 1024

    fun crc16(d: ByteArray, off: Int, len: Int): Int {
        var c = 0xFFFF
        for (i in off until off + len) {
            c = c xor ((d[i].toInt() and 0xFF) shl 8)
            repeat(8) { c = if (c and 0x8000 != 0) ((c shl 1) xor 0x1021) and 0xFFFF else (c shl 1) and 0xFFFF }
        }
        return c
    }

    private var seq = 0
    @Synchronized fun frame(type: Int, payload: ByteArray, flags: Int = 0): ByteArray {
        val f = ByteArray(payload.size + 10)
        f[0] = 0x56; f[1] = 0x4D; f[2] = type.toByte(); f[3] = flags.toByte()
        f[4] = payload.size.toByte(); f[5] = (payload.size shr 8).toByte()
        f[6] = seq.toByte(); f[7] = (seq shr 8).toByte()
        seq = (seq + 1) and 0xFFFF
        System.arraycopy(payload, 0, f, 8, payload.size)
        val c = crc16(f, 0, 8 + payload.size)
        f[8 + payload.size] = c.toByte(); f[9 + payload.size] = (c shr 8).toByte()
        return f
    }

    class Writer {
        private val b = ByteArrayOutputStream()
        fun u8(v: Int) = apply { b.write(v and 0xFF) }
        fun u16(v: Int) = apply { u8(v); u8(v shr 8) }
        fun u32(v: Int) = apply { u16(v); u16(v ushr 16) }
        fun str(s: String) = apply { val d = s.toByteArray().let { if (it.size > 255) it.copyOf(255) else it }; u8(d.size); b.write(d) }
        fun bytes(): ByteArray = b.toByteArray()
    }

    class Reader(private val d: ByteArray, private var i: Int, private val end: Int) {
        var ok = true; private set
        fun u8(): Int { if (i >= end) { ok = false; return 0 }; return d[i++].toInt() and 0xFF }
        fun u16() = u8() or (u8() shl 8)
        fun u32() = u16() or (u16() shl 16)
        fun str(): String { val n = u8(); if (i + n > end) { ok = false; return "" }; return String(d, i, n).also { i += n } }
    }
}

/**
 * Phone side of v2 for one connection. The sender thread calls [tick] before every INPUT packet and sends [outbox],
 * so a link is only ever written by one thread. The feedback reader calls [onMessage].
 */
class V2Session(private val state: ControlState, private val onProfile: (id: String, name: String, mode: Int) -> Unit) {
    val outbox = ConcurrentLinkedQueue<ByteArray>()
    @Volatile var negotiated = false; private set
    @Volatile var pcVersion = ""; private set
    @Volatile var caps = 0; private set
    @Volatile var profileName = "General"; private set
    @Volatile var pcHeartbeatAt = 0L; private set
    @Volatile var framesPerSec = 0; private set

    private var helloTries = 0
    private var nextHello = 0L
    private var nextHeartbeat = 0L
    private var frames = 0
    private var frameWindow = System.nanoTime()
    @Volatile private var pending: Triple<String, String, Int>? = null
    private var pendingSince = 0L

    /** Sender thread, ~120 Hz. */
    fun tick() {
        val now = System.nanoTime()
        if (!negotiated && helloTries < 3 && now >= nextHello) {   // old PCs never answer: give up after 3 tries
            helloTries++
            nextHello = now + 2_000_000_000L
            outbox += V2.frame(V2.HELLO, V2.Writer().u8(2).u8(0).u32(V2.PHONE_CAPS).str(V2.APP_VERSION)
                .str(android.os.Build.MODEL ?: "Android").bytes())
        }
        if (!negotiated) return
        if (caps and V2.CAP_HEARTBEAT != 0 && now >= nextHeartbeat) {
            nextHeartbeat = now + 1_000_000_000L
            outbox += V2.frame(V2.HEARTBEAT, V2.Writer().u32((now / 1_000_000).toInt()).u16(framesPerSec).u16(0).bytes())
        }
        val p = pending ?: return
        if (pendingSince == 0L) pendingSince = now
        // Never switch profile under the driver's feet: wait for released pedals, or at most 2 s.
        if ((state.throttle < 0.02f && state.brake < 0.02f) || now - pendingSince > 2_000_000_000L) {
            pending = null
            pendingSince = 0L
            profileName = p.second
            onProfile(p.first, p.second, p.third)
            outbox += V2.frame(V2.PROFILE_ACK, V2.Writer().str(p.first).u8(0).bytes())
        }
    }

    /** Reader thread. Returns a FEEDBACK2 triple (mixed, echoSeq, valid) through [onFeedback]. */
    fun onMessage(type: Int, r: V2.Reader, onFeedback: (mixed: Int, echo: Int) -> Unit) {
        countFrame()
        when (type) {
            V2.HELLO -> {
                val ver = r.u8(); val role = r.u8(); val c = r.u32(); val app = r.str(); r.str()
                if (!r.ok || ver < 2 || role != 1) return
                caps = c and V2.PHONE_CAPS
                pcVersion = app
                negotiated = true
            }
            V2.FEEDBACK2 -> {
                val echo = r.u16(); r.u8(); r.u8(); val mixed = r.u8()
                if (r.ok) onFeedback(mixed, echo)
            }
            V2.PROFILE -> {
                val id = r.str(); val name = r.str(); val mode = r.u8()
                if (r.ok && id.isNotEmpty()) pending = Triple(id, name, mode)
            }
            V2.HEARTBEAT -> pcHeartbeatAt = System.nanoTime()
        }
    }

    /** v1 feedback frames count toward the received-rate too. */
    fun countFrame() {
        frames++
        val now = System.nanoTime()
        if (now - frameWindow >= 1_000_000_000L) { framesPerSec = frames; frames = 0; frameWindow = now }
    }
}
