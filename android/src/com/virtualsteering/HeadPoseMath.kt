package com.virtualsteering

import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.asin
import kotlin.math.atan2
import kotlin.math.exp
import kotlin.math.sqrt

/**
 * Head tracking maths (no Android; tests: android/test/HeadPoseTest.kt). Takes the phone's rotation (a 3x3 row-major matrix that
 * turns device coordinates into world coordinates, from TYPE_GAME_ROTATION_VECTOR) and returns yaw, pitch and roll in degrees
 * relative to a "centre" pose, as seen from the head.
 *
 * Only rotation is measured: a phone cannot tell where the head is, so the PC sends x, y, z as 0. The phone must be mounted on the
 * head or headset; on a desk it can only report its own turning.
 *
 * Head frame (right-handed): X = right, Y = up, Z = backwards. With that frame a positive yaw is a turn to the LEFT (counter-clockwise from
 * above), a positive pitch is looking UP, and a positive roll is the right-handed turn about the backward axis. Whether that matches the sign
 * OpenTrack and the game expect has not been verified, so each axis can be inverted here (and OpenTrack has its own invert too).
 */
object HeadPoseMath {
    /** Phone on the front of a cap or visor, screen facing the way you face, top edge up. */
    const val MOUNT_FACING_WORLD = 0
    /** Phone on a headset visor with the screen toward your eyes, top edge up. */
    const val MOUNT_FACING_USER = 1

    private fun mul(a: DoubleArray, b: DoubleArray): DoubleArray {
        val o = DoubleArray(9)
        for (i in 0 until 3) for (j in 0 until 3) { var s = 0.0; for (k in 0 until 3) s += a[i * 3 + k] * b[k * 3 + j]; o[i * 3 + j] = s }
        return o
    }
    private fun transpose(a: DoubleArray) = doubleArrayOf(a[0], a[3], a[6], a[1], a[4], a[7], a[2], a[5], a[8])
    private fun finite(a: DoubleArray) = a.size == 9 && a.all { it.isFinite() }

    /** The turn from the centre pose to now, written in the centre pose's own axes. */
    fun relative(center: DoubleArray, now: DoubleArray): DoubleArray = mul(transpose(center), now)

    /** Columns of the head axes (right, up, backward) written in device coordinates. */
    private fun basis(mount: Int): DoubleArray =
        if (mount == MOUNT_FACING_USER) doubleArrayOf(1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)         // right = +x, up = +y, back = +z
        else doubleArrayOf(-1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, -1.0)                                  // right = -x, up = +y, back = -z

    fun toHead(rel: DoubleArray, mount: Int): DoubleArray { val b = basis(mount); return mul(transpose(b), mul(rel, b)) }

    /** R = Ry(yaw) * Rx(pitch) * Rz(roll), in degrees. Near straight up or down the roll is given to the yaw (no flipping, no NaN). */
    fun euler(r: DoubleArray): DoubleArray {
        val sp = (-r[5]).coerceIn(-1.0, 1.0); val pitch = asin(sp)
        val yaw: Double; val roll: Double
        if (abs(sp) > 0.99999) { yaw = atan2(-r[6], r[0]); roll = 0.0 }
        else { yaw = atan2(r[2], r[8]); roll = atan2(r[3], r[4]) }
        val d = 180.0 / PI
        return doubleArrayOf(yaw * d, pitch * d, roll * d)
    }
}

class HeadConfig(
    var mount: Int = HeadPoseMath.MOUNT_FACING_WORLD,
    var gainYaw: Float = 1f, var gainPitch: Float = 1f, var gainRoll: Float = 1f,   // 0.2 .. 4
    var deadZoneDeg: Float = 0.3f,                                                  // ignore turns smaller than this (hand-held or sensor noise)
    var smoothingMs: Int = 60,                                                      // 0 = none
    var invertYaw: Boolean = false, var invertPitch: Boolean = false, var invertRoll: Boolean = false,
    var maxYawDeg: Float = 180f, var maxPitchDeg: Float = 90f, var maxRollDeg: Float = 90f,
    var enabled: Boolean = false,
) {
    fun clamped(): HeadConfig = apply {
        mount = if (mount == HeadPoseMath.MOUNT_FACING_USER) mount else HeadPoseMath.MOUNT_FACING_WORLD
        gainYaw = gainYaw.coerceIn(0.2f, 4f); gainPitch = gainPitch.coerceIn(0.2f, 4f); gainRoll = gainRoll.coerceIn(0.2f, 4f)
        deadZoneDeg = deadZoneDeg.coerceIn(0f, 5f); smoothingMs = smoothingMs.coerceIn(0, 500)
        maxYawDeg = maxYawDeg.coerceIn(10f, 180f); maxPitchDeg = maxPitchDeg.coerceIn(10f, 90f); maxRollDeg = maxRollDeg.coerceIn(10f, 90f)
    }
    fun toJson(): String = JsonLite.write(mapOf("v" to 1, "enabled" to enabled, "mount" to mount, "gainYaw" to gainYaw, "gainPitch" to gainPitch, "gainRoll" to gainRoll,
        "deadZoneDeg" to deadZoneDeg, "smoothingMs" to smoothingMs, "invertYaw" to invertYaw, "invertPitch" to invertPitch, "invertRoll" to invertRoll,
        "maxYawDeg" to maxYawDeg, "maxPitchDeg" to maxPitchDeg, "maxRollDeg" to maxRollDeg))
    companion object {
        fun fromJson(text: String?): HeadConfig {
            val c = HeadConfig()
            val m = try { JsonLite.parse(text ?: return c) as? Map<*, *> } catch (_: JsonError) { null } ?: return c
            fun n(k: String, d: Double) = (m[k] as? Double)?.takeIf { it.isFinite() } ?: d
            fun b(k: String, d: Boolean) = (m[k] as? Boolean) ?: d
            c.enabled = b("enabled", false); c.mount = n("mount", 0.0).toInt()
            c.gainYaw = n("gainYaw", 1.0).toFloat(); c.gainPitch = n("gainPitch", 1.0).toFloat(); c.gainRoll = n("gainRoll", 1.0).toFloat()
            c.deadZoneDeg = n("deadZoneDeg", 0.3).toFloat(); c.smoothingMs = n("smoothingMs", 60.0).toInt()
            c.invertYaw = b("invertYaw", false); c.invertPitch = b("invertPitch", false); c.invertRoll = b("invertRoll", false)
            c.maxYawDeg = n("maxYawDeg", 180.0).toFloat(); c.maxPitchDeg = n("maxPitchDeg", 90.0).toFloat(); c.maxRollDeg = n("maxRollDeg", 90.0).toFloat()
            return c.clamped()
        }
    }
}

/** Turns rotation matrices into the pose to send: centre, dead zone, gain, smoothing (real time, not per sample), invert, limits. */
class HeadPose(var cfg: HeadConfig = HeadConfig()) {
    class Sample(val yaw: Float, val pitch: Float, val roll: Float)

    private var center: DoubleArray? = null
    private var out = floatArrayOf(0f, 0f, 0f)
    private var ready = false
    private var lastT = 0L

    /** The next sample becomes the new centre (what "straight ahead" means). */
    fun recenter() { center = null; ready = false }

    /** [rotation]: row-major device-to-world matrix; [tNanos]: sensor time. Returns null for an unusable matrix (tracking lost). */
    fun update(rotation: DoubleArray, tNanos: Long): Sample? {
        if (!finiteMatrix(rotation)) return null
        val c = center ?: rotation.copyOf().also { center = it }
        val e = HeadPoseMath.euler(HeadPoseMath.toHead(HeadPoseMath.relative(c, rotation), cfg.mount))
        val cfg = cfg
        val raw = floatArrayOf(shape(e[0], cfg.gainYaw, cfg.invertYaw, cfg.maxYawDeg), shape(e[1], cfg.gainPitch, cfg.invertPitch, cfg.maxPitchDeg), shape(e[2], cfg.gainRoll, cfg.invertRoll, cfg.maxRollDeg))
        if (!ready || cfg.smoothingMs == 0) { out = raw; ready = true }
        else {
            val dt = ((tNanos - lastT) / 1e9).coerceIn(0.0, 0.2)
            val k = (1 - exp(-dt / (cfg.smoothingMs / 1000.0))).toFloat()
            for (i in 0 until 3) out[i] = if (abs(raw[i] - out[i]) > 180f) raw[i] else out[i] + k * (raw[i] - out[i])   // across the +-180 wrap: jump, never sweep
        }
        lastT = tNanos
        return Sample(out[0], out[1], out[2])
    }

    private fun shape(deg: Double, gain: Float, invert: Boolean, limit: Float): Float {
        val dz = cfg.deadZoneDeg
        val a = abs(deg).toFloat()
        // The dead zone is subtracted, so the output starts from 0 at its edge (no step).
        var v = if (a <= dz) 0f else (a - dz) * gain
        if (deg < 0) v = -v
        if (invert) v = -v
        return v.coerceIn(-limit, limit)
    }

    private fun finiteMatrix(r: DoubleArray): Boolean {
        if (r.size != 9 || r.any { !it.isFinite() }) return false
        // A rotation matrix has unit-length rows: refuse sensor garbage instead of turning it into a wild angle.
        for (i in 0 until 3) { val n = sqrt(r[i * 3] * r[i * 3] + r[i * 3 + 1] * r[i * 3 + 1] + r[i * 3 + 2] * r[i * 3 + 2]); if (abs(n - 1.0) > 0.05) return false }
        return true
    }
}
