package com.virtualsteering

import kotlin.math.abs
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.min

/**
 * Shooter camera aim: finger movement in, right-stick values out. No Android classes (tests: android/test/ShooterAimTest.kt).
 * Two threads touch it: the UI thread feeds finger events ([down] / [move] / [up]), the sender thread calls [step] about
 * 120 times a second. The finger speed and the flick bank are shared between them under [lock].
 *
 * Swipe mode: finger SPEED (measured from touch event timestamps, so it does not depend on the screen's event rate) becomes
 * stick deflection; a still finger stops the camera. A flick faster than a full stick is banked and played out right after,
 * so the camera turns as far as the finger moved. Stick mode: the finger's offset from where it went down is the stick.
 * Who owns the camera (one finger at a time) is decided by TouchOwnership; callers only pass events of the owner to [move].
 */
class ShooterAim(private val clock: () -> Long = System::nanoTime) {
    /** Settings that shape the output; read fresh every [step] so the settings dialog works live. */
    class Params(
        var sens: Float = 1f,            // overall speed (already includes the AIM-button factor)
        var sensY: Float = 1f,           // vertical speed relative to horizontal
        var lookStick: Boolean = false,
        var expo: Float = 0.2f,
        var boost: Float = 0.12f,
        var dp: Float = 1f,              // pixels per dp
    )

    private val lock = Any()
    private val last = HashMap<Int, FloatArray>()      // pointer -> last x, y
    private val lastT = HashMap<Int, Long>()           // pointer -> last move event time (ms)
    private val lookFrom = HashMap<Int, FloatArray>()  // stick mode: where the finger went down
    private var fingerVX = 0f; private var fingerVY = 0f   // px/s, guarded by lock
    @Volatile private var lastMoveNs = 0L
    private var clearBank = false                          // guarded by lock
    private var bankX = 0f; private var bankY = 0f         // sender thread only
    @Volatile private var lookX = 0f
    @Volatile private var lookY = 0f
    /** Smoothed stick output of the last [step]. */
    var outX = 0f; private set
    var outY = 0f; private set

    // ---------- UI thread ----------
    /** A finger went down on AIM or FIRE. [claimed]: it now drives the camera (starts from rest). [isAim]: touching AIM again stops a coasting camera. */
    fun down(pid: Int, x: Float, y: Float, tMs: Long, claimed: Boolean, isAim: Boolean) {
        last[pid] = floatArrayOf(x, y); lastT[pid] = tMs
        lookFrom[pid] = floatArrayOf(x, y)
        if (claimed) { synchronized(lock) { fingerVX = 0f; fingerVY = 0f }; lookX = 0f; lookY = 0f }
        if (isAim) synchronized(lock) { clearBank = true }
    }

    /** The camera owner moved. */
    fun move(pid: Int, x: Float, y: Float, tMs: Long, lookStick: Boolean, dp: Float) {
        if (lookStick) {
            val o = lookFrom[pid] ?: return
            val lx = (x - o[0]) / (70 * dp); val ly = (o[1] - y) / (70 * dp)
            val len = max(1f, hypot(lx, ly))
            if (hypot(lx, ly) < 0.08f) { lookX = 0f; lookY = 0f } else { lookX = lx / len; lookY = ly / len }
            return
        }
        val l = last[pid] ?: return
        val dt = (tMs - (lastT[pid] ?: tMs)) / 1000f
        if (dt < 0.003f) return   // same frame: wait for the next event, keep the start point
        val k = if (dt > 0.06f) 1f else AimMath.alpha(dt, AimMath.FINGER_TAU)   // after a pause take the new speed as is
        synchronized(lock) {
            fingerVX += k * ((x - l[0]) / dt - fingerVX)
            fingerVY += k * ((y - l[1]) / dt - fingerVY)
            lastMoveNs = clock()
        }
        l[0] = x; l[1] = y; lastT[pid] = tMs
    }

    /** A finger lifted. [wasOwner]: it was the camera owner, so the stick look returns to center. */
    fun up(pid: Int, wasOwner: Boolean) {
        last.remove(pid); lastT.remove(pid); lookFrom.remove(pid)
        if (wasOwner) { lookX = 0f; lookY = 0f }
    }

    /** Cancel, focus loss, rotation: forget every finger and stop the camera. The smoothed output decays by itself. */
    fun clearAll() {
        last.clear(); lastT.clear(); lookFrom.clear()
        lookX = 0f; lookY = 0f
        synchronized(lock) { fingerVX = 0f; fingerVY = 0f; clearBank = true }
    }

    // ---------- sender thread ----------
    /** The weapon wheel took over the right stick: no camera movement at all. */
    fun neutral() { outX = 0f; outY = 0f; bankX = 0f; bankY = 0f }
    /** Only the smoothed output, e.g. while the wheel's release-hold owns the stick. */
    fun zeroOutput() { outX = 0f; outY = 0f }

    /** One output step. [dt]: seconds since the last step (0..0.05). Result in [outX] / [outY]. */
    fun step(dt: Float, p: Params) {
        val vx: Float; val vy: Float
        synchronized(lock) {
            if (clearBank) { bankX = 0f; bankY = 0f; clearBank = false }
            if (clock() - lastMoveNs > 50_000_000L) { fingerVX = 0f; fingerVY = 0f }   // finger resting (no move for 50 ms) = stop turning
            vx = fingerVX; vy = fingerVY
        }
        val full = 450f / p.sens
        // Curve the swipe as one vector, so slow diagonal aim keeps its direction.
        var nx: Float; var ny: Float
        var mag: Float
        if (p.lookStick) {
            nx = lookX; ny = lookY
            mag = hypot(nx, ny)
        } else {
            nx = vx / p.dp / full; ny = -vy / p.dp / full * p.sensY
            mag = hypot(nx, ny)
            if (mag > 1f) {
                bankX += (nx - nx / mag) * dt; bankY += (ny - ny / mag) * dt
            } else if (bankX != 0f || bankY != 0f) {
                val left = hypot(bankX, bankY)
                if (nx * bankX + ny * bankY < 0f || left < 0.002f) { bankX = 0f; bankY = 0f }   // turned back: drop it
                else if (dt > 0f) {
                    val use = min(left, (1f - mag) * dt)
                    val ux = bankX / left; val uy = bankY / left
                    nx += ux * use / dt; ny += uy * use / dt
                    bankX -= ux * use; bankY -= uy * use
                    mag = hypot(nx, ny)
                }
            }
            val b = hypot(bankX, bankY)
            if (b > 0.25f) { bankX *= 0.25f / b; bankY *= 0.25f / b }
        }
        var out = AimMath.curve(mag, p.expo, p.boost)
        if (p.lookStick) out *= p.sens.coerceAtMost(1f)
        val tx = if (mag > 0f) nx / mag * out else 0f
        val ty = if (mag > 0f) ny / mag * out else 0f
        val smooth = AimMath.alpha(dt, AimMath.OUTPUT_TAU)   // by time, so a 60 Hz sender feels the same as 120 Hz
        outX += smooth * (tx - outX); outY += smooth * (ty - outY)
        if (abs(outX) < 0.01f) outX = 0f
        if (abs(outY) < 0.01f) outY = 0f
    }
}
