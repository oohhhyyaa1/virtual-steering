package com.virtualsteering

import android.content.Context
import android.os.Build
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import kotlin.math.max

/**
 * Reads what the PC sends back (8-byte frames, see PROTOCOL.md):
 *  - game rumble -> phone vibration
 *  - echo of the newest packet number the PC got -> round-trip time ("ping")
 */
class Feedback(context: Context, private val settings: Settings) {
    @Volatile var pingMs = -1f; private set
    @Volatile var rumble = 0; private set           // 0..255, what the phone is vibrating at
    @Volatile var lastFrameAt = 0L; private set      // nanoTime of the last frame from the PC
    /** Spread of the last ~500 round trips (median / 95th / 99th), reported to the PC in the heartbeat. */
    val latency = LatencyStats()

    private val sentAt = LongArray(65536)            // send time of each packet seq
    private val vibrator: Vibrator? =
        if (Build.VERSION.SDK_INT >= 31) (context.getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as VibratorManager).defaultVibrator
        else @Suppress("DEPRECATION") (context.getSystemService(Context.VIBRATOR_SERVICE) as Vibrator)
    private val amplitudeControl = vibrator?.hasAmplitudeControl() == true
    private val gameAudio = android.media.AudioAttributes.Builder().setUsage(android.media.AudioAttributes.USAGE_GAME).build()

    /** Sender thread: remember when each packet left, to time the echo. */
    fun onSent(seq: Int) { sentAt[seq and 0xFFFF] = System.nanoTime() }

    /** Reader loop for one link. Returns when the link closes or [running] goes false. */
    fun run(link: Link, running: () -> Boolean) {
        val buf = ByteArray(2048)   // a UDP datagram must fit whole (screenshot chunks are ~1 KB)
        val pending = java.io.ByteArrayOutputStream()
        lastFrameAt = System.nanoTime()   // start the clock: a PC that never answers must show up as silent too
        try {
            while (running()) {
                val n = link.read(buf)
                if (n <= 0) { if (System.nanoTime() - lastFrameAt > 300_000_000L) vibrate(0); continue }
                pending.write(buf, 0, n)
                val data = pending.toByteArray()
                var i = 0
                while (data.size - i >= 2) {
                    if (data[i] == 0x56.toByte() && data[i + 1] == 0x46.toByte()) {   // 'V','F' v1 feedback
                        if (data.size - i < FRAME) break
                        val large = data[i + 2].toInt() and 0xFF
                        val small = data[i + 3].toInt() and 0xFF
                        val echo = (data[i + 4].toInt() and 0xFF) or ((data[i + 5].toInt() and 0xFF) shl 8)
                        session?.countFrame()
                        onFrame(max(large, (small * 0.7f).toInt()), echo)
                        i += FRAME
                    } else if (data[i] == 0x56.toByte() && data[i + 1] == 0x4D.toByte()) {   // 'V','M' v2 message
                        if (data.size - i < 8) break
                        val len = (data[i + 4].toInt() and 0xFF) or ((data[i + 5].toInt() and 0xFF) shl 8)
                        if (len > V2.MAX_PAYLOAD) { i++; continue }
                        if (data.size - i < len + 10) break
                        val crc = (data[i + 8 + len].toInt() and 0xFF) or ((data[i + 9 + len].toInt() and 0xFF) shl 8)
                        if (V2.crc16(data, i, 8 + len) != crc) { i++; continue }
                        val type = data[i + 2].toInt() and 0xFF
                        session?.onMessage(type, V2.Reader(data, i + 8, i + 8 + len)) { mixed, echo, pattern -> onFrame(mixed, echo, pattern) }
                        i += len + 10
                    } else i++   // misaligned: resync on the magic bytes
                }
                if (data.size - i > 4096) i = data.size   // garbage: never grow without bound
                pending.reset()
                pending.write(data, i, data.size - i)
            }
        } catch (_: Exception) {
            // link closed; the sender thread reports the disconnect
        } finally {
            vibrate(0)
            pingMs = -1f
            latency.clear()
        }
    }

    /** v2 state for the current link; the reader hands it every 'V''M' message. */
    @Volatile var session: V2Session? = null

    /** [level] 0..255: v1 = max(heavy, light*0.7) computed here, v2 = the PC's mixed intensity. */
    private fun onFrame(level: Int, echo: Int, pattern: Int = 0) {
        val now = System.nanoTime()
        lastFrameAt = now
        val sent = sentAt[echo]
        if (sent != 0L) {
            val rtt = (now - sent) / 1e6f
            if (rtt in 0f..2000f) { pingMs = if (pingMs < 0) rtt else pingMs * 0.85f + rtt * 0.15f; latency.record(rtt) }
        }
        val amp = if (!settings.rumbleOn) 0 else (level * settings.rumbleStrength).toInt()
        vibrate(amp.coerceIn(0, 255), pattern)
    }

    /** Test from the settings screen: one effect-like pulse at the current strength. */
    fun test(pattern: Int) {
        val amp = (200 * settings.rumbleStrength).toInt().coerceIn(1, 255)
        planner = HapticPlan.Planner()   // a test always plays, whatever the last game frame was
        vibrate(amp, pattern)
    }

    private var planner = HapticPlan.Planner()

    /** pattern: HapticPlan (0 steady, 1 pulses, 2 buzz, 3 click, 4 impact, 5 rough). The planner decides if and when to start. */
    private fun vibrate(amp: Int, pattern: Int = 0) {
        val v = vibrator ?: return
        rumble = amp
        // A phone that can only buzz at full strength skips faint rumble instead of buzzing hard for it.
        val level = if (!amplitudeControl && amp in 8..59) 0 else amp
        when (val action = planner.next(level, pattern, System.nanoTime() / 1_000_000L)) {
            is HapticPlan.Action.None -> {}
            is HapticPlan.Action.Cancel -> v.cancel()
            is HapticPlan.Action.Start -> {
                val w = HapticPlan.wave(action.pattern)
                val effect = if (amplitudeControl)
                    VibrationEffect.createWaveform(w.timings, IntArray(w.share.size) { i -> if (w.share[i] <= 0f) 0 else (action.amp * w.share[i]).toInt().coerceIn(1, 255) }, -1)
                else VibrationEffect.createWaveform(w.timings, -1)
                // Tag it as game vibration: follows the media intensity setting, not touch feedback (which users often turn off).
                @Suppress("DEPRECATION")
                v.vibrate(effect, gameAudio)
            }
        }
    }

    fun stop() { vibrate(0) }

    companion object { const val FRAME = 8 }
}
