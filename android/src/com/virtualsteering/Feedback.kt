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

    private val sentAt = LongArray(65536)            // send time of each packet seq
    private val vibrator: Vibrator? =
        if (Build.VERSION.SDK_INT >= 31) (context.getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as VibratorManager).defaultVibrator
        else @Suppress("DEPRECATION") (context.getSystemService(Context.VIBRATOR_SERVICE) as Vibrator)
    private val amplitudeControl = vibrator?.hasAmplitudeControl() == true
    private val gameAudio = android.media.AudioAttributes.Builder().setUsage(android.media.AudioAttributes.USAGE_GAME).build()
    private var vibAmp = 0
    private var vibAt = 0L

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
            if (rtt in 0f..2000f) pingMs = if (pingMs < 0) rtt else pingMs * 0.85f + rtt * 0.15f
        }
        val amp = if (!settings.rumbleOn) 0 else (level * settings.rumbleStrength).toInt()
        vibrate(amp.coerceIn(0, 255), pattern)
    }

    /** Keeps a short vibration going while the game rumbles; re-issued ~every 100 ms so it feels continuous. */
    /** Test from the settings screen: one effect-like pulse at the current strength. */
    fun test(pattern: Int) {
        val amp = (200 * settings.rumbleStrength).toInt().coerceIn(1, 255)
        vibAmp = 0; vibrate(amp, pattern)
    }

    private var vibPattern = 0

    /** pattern: 0 steady, 1 pulses (ABS, shifts), 2 buzz (RPM, kerbs). */
    private fun vibrate(amp: Int, pattern: Int = 0) {
        val v = vibrator ?: return
        rumble = amp
        val now = System.nanoTime()
        if (amp < 8) {
            if (vibAmp != 0) { v.cancel(); vibAmp = 0 }
            return
        }
        if (!amplitudeControl && amp < 60) return   // phone can only buzz at full strength: skip faint rumble
        if (kotlin.math.abs(amp - vibAmp) < 12 && pattern == vibPattern && now - vibAt < 100_000_000L) return
        vibAmp = amp
        vibPattern = pattern
        vibAt = now
        val a = if (amplitudeControl) amp else VibrationEffect.DEFAULT_AMPLITUDE
        val effect = when {
            pattern == 1 && amplitudeControl -> VibrationEffect.createWaveform(longArrayOf(0, 35, 25, 35, 25, 40), intArrayOf(0, a, 0, a, 0, a), -1)
            pattern == 2 && amplitudeControl -> VibrationEffect.createWaveform(longArrayOf(0, 20, 12, 20, 12, 20, 12, 20, 12, 20), intArrayOf(0, a, a / 4, a, a / 4, a, a / 4, a, a / 4, a), -1)
            else -> VibrationEffect.createOneShot(160, a)
        }
        // Tag it as game vibration: follows the media intensity setting, not touch feedback (which users often turn off).
        @Suppress("DEPRECATION")
        v.vibrate(effect, gameAudio)
    }

    fun stop() { vibrate(0) }

    companion object { const val FRAME = 8 }
}
