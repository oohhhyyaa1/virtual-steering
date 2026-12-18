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
    const val SHOT_REQUEST = 0x08
    const val SHOT_INFO = 0x09
    const val SHOT_DATA = 0x0A
    const val SHOT_NEED = 0x0B
    const val KEYS = 0x0C
    const val PRESS_COUNTS = 0x0D

    const val CAP_FEEDBACK2 = 1 shl 0
    const val CAP_TELEMETRY = 1 shl 1
    const val CAP_PROFILE = 1 shl 2
    const val CAP_HEARTBEAT = 1 shl 4
    const val CAP_SCREENSHOT = 1 shl 5
    const val CAP_SHOOTER = 1 shl 6
    const val CAP_KEYS = 1 shl 7
    const val CAP_PRESS_COUNTS = 1 shl 8
    const val CAP_AUTH = 1 shl 9
    const val SIGNED_INPUT = 0x0E
    const val PHONE_CAPS = CAP_FEEDBACK2 or CAP_TELEMETRY or CAP_PROFILE or CAP_HEARTBEAT or CAP_SCREENSHOT or CAP_SHOOTER or CAP_KEYS or CAP_PRESS_COUNTS or CAP_AUTH
    const val APP_VERSION = "1.3.4"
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
        require(payload.size <= MAX_PAYLOAD) { "Protocol v2 payload exceeds $MAX_PAYLOAD bytes" }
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
        fun i8() = u8().toByte().toInt()
        fun f32() = Float.fromBits(u32())
        fun str(): String { val n = u8(); if (i + n > end) { ok = false; return "" }; return String(d, i, n).also { i += n } }
        /** Copy of the unread bytes. */
        fun rest(): ByteArray = d.copyOfRange(i, end).also { i = end }
    }
}

/**
 * Phone side of v2 for one connection. The sender thread calls [tick] before every INPUT packet and sends [outbox],
 * so a link is only ever written by one thread. The feedback reader calls [onMessage].
 */
/** Game data from the PC (SPEC-v2 §2.3). A field is only meaningful when its bit in [valid] is set. */
class Telemetry(
    val valid: Int, val gameId: Int, val sessionState: Int, val speedMps: Float, val rpm: Float, val maxRpm: Float, val gear: Int,
    val fuel: Float, val fuelCap: Float, val engineTemp: Float, val oilTemp: Float, val tyres: FloatArray,
    val lap: Int, val lapMs: Long, val lastLapMs: Long, val bestLapMs: Long, val position: Int, val flags: Int,
    val throttle: Float, val brake: Float, val steer: Float,
) {
    fun has(bit: Int) = valid and bit != 0
    companion object {
        const val SPEED = 1 shl 0; const val RPM = 1 shl 1; const val MAX_RPM = 1 shl 2; const val GEAR = 1 shl 3
        const val FUEL = 1 shl 4; const val FUEL_CAP = 1 shl 5; const val ENGINE_TEMP = 1 shl 6; const val OIL_TEMP = 1 shl 7
        const val TYRES = 1 shl 8; const val LAP = 1 shl 9; const val LAP_TIME = 1 shl 10; const val LAST_LAP = 1 shl 11
        const val BEST_LAP = 1 shl 12; const val POSITION = 1 shl 13; const val FLAGS = 1 shl 14; const val INPUTS = 1 shl 15
        const val FLAG_ABS = 1; const val FLAG_TC = 2; const val FLAG_PIT = 4; const val FLAG_OFFTRACK = 8

        fun read(r: V2.Reader): Telemetry? {
            val valid = r.u32(); r.u32()
            val t = Telemetry(valid, r.u8(), r.u8(), r.f32(), r.f32(), r.f32(), r.i8(), r.f32(), r.f32(), r.f32(), r.f32(),
                floatArrayOf(r.f32(), r.f32(), r.f32(), r.f32()), r.u16(), r.u32().toLong() and 0xFFFFFFFFL,
                r.u32().toLong() and 0xFFFFFFFFL, r.u32().toLong() and 0xFFFFFFFFL, r.u8(), r.u8(), r.f32(), r.f32(), r.f32())
            return if (r.ok) t else null
        }
    }
}

class V2Session(private val state: ControlState, private val ping: () -> Float = { -1f },
                private val pair: Pairing.Key? = null,
                private val percentiles: () -> IntArray? = { null },
                private val onProfile: (id: String, name: String, mode: Int) -> Unit) {
    @Volatile var telemetry: Telemetry? = null; private set
    @Volatile var telemetryAt = 0L; private set
    /** Newest game data, or null when the PC sent none in the last second. */
    fun liveTelemetry(): Telemetry? = telemetry?.takeIf { System.nanoTime() - telemetryAt < 1_000_000_000L }
    val outbox = ConcurrentLinkedQueue<ByteArray>()
    @Volatile var negotiated = false; private set
    /** The PC maps shooter aim up/down (right stick Y). Older PCs still get move, fire, buttons and aim left/right. */
    fun shooterAim() = negotiated && caps and V2.CAP_SHOOTER != 0
    /** Keyboard mode on the PC: the key each action presses ([0] car and shooter, [1] plane), else null. */
    @Volatile private var keyNames: List<Array<String>>? = null
    fun keysFor(mode: Int): Array<String>? = keyNames?.getOrNull(if (mode == Protocol.MODE_PLANE) 1 else 0)
    @Volatile var pcVersion = ""; private set
    // Pairing: the nonce we sent in HELLO, the session key once the PC's HELLO arrived, and what the PC told us.
    private val phoneNonce = Pairing.newNonce()
    @Volatile private var sessionKey: ByteArray? = null
    @Volatile private var pcRequiresPairing = false
    @Volatile private var lastRxAt = 0L

    /**
     * The datagram to send for this input packet. Signed when paired and the PC knows our key. If the PC has gone quiet
     * for a second (restarted, lost its session) and does not demand pairing, the plain packet is sent so control
     * resumes at once instead of waiting for a new HELLO.
     */
    fun wrapInput(packet: ByteArray): ByteArray {
        val key = sessionKey ?: return packet
        if (!pcRequiresPairing && System.nanoTime() - lastRxAt > 1_000_000_000L) return packet
        return V2.frame(V2.SIGNED_INPUT, packet + Pairing.inputMac(key, packet))
    }
    @Volatile var caps = 0; private set
    /** The PC takes PRESS_COUNTS (exact tap recovery); otherwise the 1-bit parity in the input packet is all it has. */
    fun pressCounts() = negotiated && caps and V2.CAP_PRESS_COUNTS != 0
    @Volatile var profileName = "General"; private set
    @Volatile var pcHeartbeatAt = 0L; private set
    @Volatile var framesPerSec = 0; private set

    /** Screenshot result: name and JPEG bytes, or null bytes when it failed or timed out. Runs on the sender thread. */
    @Volatile var onShot: ((name: String, jpeg: ByteArray?) -> Unit)? = null
    private var shotId = 0
    @Volatile private var shot: ShotAssembler? = null
    @Volatile private var shotName = ""
    @Volatile private var shotLastData = 0L
    @Volatile private var shotStarted = 0L
    @Volatile private var shotWaiting = false
    @Volatile private var shotFailed = false

    /** Screenshot download progress 0..1 while one is coming, else -1 (for a progress indicator). */
    fun shotProgress(): Float = if (!shotWaiting) -1f else shot?.progress ?: 0f

    /** Asks the PC for a screenshot. False if this PC can't do it (older PC app or v1). */
    fun requestShot(): Boolean {
        if (!negotiated || caps and V2.CAP_SCREENSHOT == 0) return false
        shotId = (shotId + 1) and 0xFF
        shot = null; shotFailed = false
        shotStarted = System.nanoTime(); shotLastData = shotStarted; shotWaiting = true
        outbox += V2.frame(V2.SHOT_REQUEST, V2.Writer().u8(shotId).bytes())
        return true
    }

    /** Gives up on the transfer and tells the PC to drop it. */
    fun cancelShot() {
        if (!shotWaiting) return
        shotWaiting = false
        outbox += V2.frame(V2.SHOT_NEED, V2.Writer().u8(shotId).u16(0).bytes())   // "I have it" also frees the PC's copy
    }

    /** Sender thread: finish, ask for missing chunks, or give up. */
    private fun shotTick(now: Long) {
        if (!shotWaiting) return
        if (shotFailed) { shotWaiting = false; onShot?.invoke("", null); return }
        // A slow link may need a while, so the clock is "no data for 8 s", not the whole transfer; 2 minutes is the hard cap.
        if (now - shotLastData > 8_000_000_000L || now - shotStarted > 120_000_000_000L) { shotWaiting = false; onShot?.invoke("", null); return }
        val sh = shot ?: return
        if (sh.complete) {
            shotWaiting = false
            outbox += V2.frame(V2.SHOT_NEED, V2.Writer().u8(shotId).u16(0).bytes())
            // Never put a broken image into the gallery.
            onShot?.invoke(shotName, if (sh.looksLikeJpeg()) sh.bytes else null)
            return
        }
        if (now - shotLastData > 400_000_000L && now - shotAskedAt > 400_000_000L) {   // quiet for 0.4 s: list what is missing
            shotAskedAt = now
            val missing = sh.missing(400)
            val w = V2.Writer().u8(shotId).u16(missing.size)
            for (m in missing) w.u16(m)
            outbox += V2.frame(V2.SHOT_NEED, w.bytes())
        }
    }
    private var shotAskedAt = 0L

    private var helloTries = 0
    private var nextHello = 0L
    private var nextHeartbeat = 0L
    private var frames = 0
    private var frameWindow = System.nanoTime()
    @Volatile private var pending: Triple<String, String, Int>? = null
    private var pendingSince = 0L
    private var applied: Triple<String, String, Int>? = null

    /** Sender thread, ~120 Hz. */
    fun tick() {
        val now = System.nanoTime()
        // The PC app was restarted, or the network was gone for a while: introduce ourselves again.
        if (negotiated && caps and V2.CAP_HEARTBEAT != 0 && pcHeartbeatAt != 0L && now - pcHeartbeatAt > 4_000_000_000L) {
            negotiated = false; helloTries = 0; nextHello = now
        }
        // Quickly at first (a weak network drops some), then every 5 s in case the PC app starts later.
        if (!negotiated && now >= nextHello) {
            helloTries++
            nextHello = now + if (helloTries < 6) 700_000_000L else 5_000_000_000L
            val hello = V2.Writer().u8(2).u8(0).u32(V2.PHONE_CAPS).str(V2.APP_VERSION).str(android.os.Build.MODEL ?: "Android")
            if (pair != null) { hello.u8(1); for (b in pair.id) hello.u8(b.toInt()); for (b in phoneNonce) hello.u8(b.toInt()) }
            outbox += V2.frame(V2.HELLO, hello.bytes())
        }
        if (!negotiated) return
        shotTick(now)
        if (caps and V2.CAP_HEARTBEAT != 0 && now >= nextHeartbeat) {
            nextHeartbeat = now + 1_000_000_000L
            val p = ping()
            // After the ping: median, 95th and 99th percentile of recent round trips (0xFFFF = not enough data yet).
            val q = percentiles()
            outbox += V2.frame(V2.HEARTBEAT, V2.Writer().u32((now / 1_000_000).toInt()).u16(framesPerSec).u16(0)
                .u16(if (p >= 0) p.toInt().coerceAtMost(60000) else 0xFFFF)
                .u16(q?.get(0) ?: 0xFFFF).u16(q?.get(1) ?: 0xFFFF).u16(q?.get(2) ?: 0xFFFF).bytes())
        }
        val p = pending ?: return
        if (pendingSince == 0L) pendingSince = now
        // Never switch profile under the driver's feet: wait for released pedals, or at most 2 s.
        if ((state.throttle < 0.02f && state.brake < 0.02f) || now - pendingSince > 2_000_000_000L) {
            pending = null
            pendingSince = 0L
            profileName = p.second
            // The same profile again after a reconnect must not reset the screen under the player's fingers.
            if (p != applied) { applied = p; onProfile(p.first, p.second, p.third) }
            outbox += V2.frame(V2.PROFILE_ACK, V2.Writer().str(p.first).u8(0).bytes())
        }
    }

    /** Reader thread. Returns a FEEDBACK2 triple (mixed, echoSeq, valid) through [onFeedback]. */
    fun onMessage(type: Int, r: V2.Reader, onFeedback: (mixed: Int, echo: Int, pattern: Int) -> Unit) {
        countFrame()
        when (type) {
            V2.HELLO -> {
                val ver = r.u8(); val role = r.u8(); val c = r.u32(); val app = r.str(); r.str()
                if (!r.ok || ver < 2 || role != 1) return
                caps = c and V2.PHONE_CAPS
                // Optional trailer from pairing-capable PCs: u8 flags (bit0 key known, bit1 pairing required), pcNonce[16]
                val flags = r.u8()
                val pcNonce = ByteArray(16) { r.u8().toByte() }
                if (r.ok && caps and V2.CAP_AUTH != 0) {
                    pcRequiresPairing = flags and 2 != 0
                    sessionKey = if (pair != null && flags and 1 != 0) Pairing.sessionKey(pair.secret, phoneNonce, pcNonce) else null
                    Pairing.status = when {
                        sessionKey != null -> "Paired: input is signed"
                        pair == null && pcRequiresPairing -> "This PC needs pairing: enter its code"
                        pair != null -> "This PC does not know the saved code: make a new one on the PC"
                        else -> "Not paired"
                    }
                } else { sessionKey = null; pcRequiresPairing = false; Pairing.status = if (pair != null) "This PC has no pairing support" else "" }
                pcVersion = app
                pcHeartbeatAt = System.nanoTime()
                negotiated = true
            }
            V2.FEEDBACK2 -> {
                val echo = r.u16(); r.u8(); r.u8(); val mixed = r.u8(); val pattern = r.u8()
                if (r.ok) onFeedback(mixed, echo, pattern)
            }
            V2.PROFILE -> {
                val id = r.str(); val name = r.str(); val mode = r.u8()
                if (r.ok && id.isNotEmpty()) pending = Triple(id, name, mode)
            }
            V2.KEYS -> {   // output mode, actions per map, then the key names of both maps
                val output = r.u8(); val n = r.u8()
                val maps = List(2) { Array(n) { r.str() } }
                if (r.ok) keyNames = if (output == 1) maps else null
            }
            V2.HEARTBEAT -> pcHeartbeatAt = System.nanoTime()
            V2.SHOT_INFO -> {
                val id = r.u8(); val ok = r.u8(); val size = r.u32(); val chunks = r.u16(); val name = r.str()
                if (!r.ok || id != shotId || !shotWaiting || shot != null) return   // a repeated INFO must not wipe a running download
                if (ok == 0) { shotFailed = true; return }
                val sh = ShotAssembler.begin(size, chunks)
                if (sh == null) { shotFailed = true; return }
                shotName = name; shot = sh
                shotLastData = System.nanoTime()
            }
            V2.SHOT_DATA -> {
                val id = r.u8(); val idx = r.u16()
                val sh = shot
                if (!r.ok || id != shotId || sh == null) return
                if (sh.onChunk(idx, r.rest())) shotLastData = System.nanoTime()
            }
            V2.TELEMETRY -> Telemetry.read(r)?.let { telemetry = it; telemetryAt = System.nanoTime() }
        }
    }

    /** v1 feedback frames count toward the received-rate too. */
    fun countFrame() {
        lastRxAt = System.nanoTime()
        frames++
        val now = System.nanoTime()
        if (now - frameWindow >= 1_000_000_000L) { framesPerSec = frames; frames = 0; frameWindow = now }
    }
}
