package com.virtualsteering

/**
 * The weapon wheel's state and rules, without any drawing or Android classes (tests: android/test/WeaponWheelStateTest.kt).
 * The wheel is open while its button is held (or latched by a tap). While open, the right stick points at a slot and the
 * PREV / NEXT / PAGE keys can be held by other fingers. [T] is the control that opened it.
 *
 * Safety rules: [close] returns everything to neutral at once (cancel, focus loss, rotation); a normal release keeps the
 * chosen direction on the stick for [commitNs] so the game can read the slot, but only on that path.
 */
class WeaponWheelState<T : Any>(private val commitNs: Long = 70_000_000L) {
    @Volatile var control: T? = null; private set
    val isOpen get() = control != null
    /** Finger holding the wheel button; [NONE] when the wheel is latched open. */
    var holder = NONE; private set
    val latched get() = control != null && holder == NONE
    var pressX = 0f; private set
    var pressY = 0f; private set
    /** Stick direction while open (screen up = +y), 0/0 = nothing chosen yet. */
    @Volatile var x = 0f; private set
    @Volatile var y = 0f; private set
    /** Buttons held by the extra keys (PREV / NEXT / PAGE). */
    @Volatile var bits = 0; private set
    val chosen get() = x != 0f || y != 0f

    private var slot = -1
    private val fingers = HashMap<Int, String>()
    @Volatile private var commitX = 0f
    @Volatile private var commitY = 0f
    @Volatile private var commitUntil = 0L

    fun open(c: T, pointerId: Int, px: Float, py: Float) {
        holder = pointerId; pressX = px; pressY = py
        x = 0f; y = 0f; bits = 0; slot = -1
        fingers.clear()
        control = c
    }

    /** Everything back to neutral. Also forgets a pending release-hold: an interruption must never leave a selection on the stick. */
    fun close() {
        control = null; holder = NONE; fingers.clear(); bits = 0; x = 0f; y = 0f; slot = -1
        commitUntil = 0L
    }

    /**
     * Points the stick along ([dx], [dy]) once the finger is [min] px from the center; a smaller move keeps the last choice.
     * True when the finger moved into a different slot than before (the caller plays a tick).
     */
    fun point(dx: Float, dy: Float, min: Float): Boolean {
        val len = kotlin.math.hypot(dx, dy)
        if (len < min) return false
        x = dx / len; y = -dy / len
        val s = WheelMath.slot(dx, dy, min, slot)
        if (s >= 0 && s != slot) { val tick = slot >= 0; slot = s; return tick }
        return false
    }

    fun addFinger(pointerId: Int, name: String) { fingers[pointerId] = name }
    fun fingerName(pointerId: Int): String? = fingers[pointerId]
    fun hasKeyHeld(name: String) = fingers.containsValue(name)
    /** True if that finger was on the overlay. Call [updateBits] afterwards. */
    fun removeFinger(pointerId: Int) = fingers.remove(pointerId) != null
    /** [keys]: key name -> button bit of the keys that exist. */
    fun updateBits(keys: List<Pair<String, Int>>) {
        var b = 0
        for ((name, bit) in keys) if (fingers.containsValue(name)) b = b or bit
        bits = b
    }

    /**
     * The finger holding the wheel button lifted. Latch mode with a normal release keeps the wheel open for taps; otherwise it
     * closes, and a normal release ([fire]) with a slot chosen holds that direction on the stick for a moment.
     */
    fun releaseHolder(pointerId: Int, fire: Boolean, latchMode: Boolean, nowNs: Long) {
        if (control == null || pointerId != holder) return
        if (latchMode && fire) { holder = NONE; return }
        val cx = x; val cy = y
        close()
        if (fire && (cx != 0f || cy != 0f)) { commitX = cx; commitY = cy; commitUntil = nowNs + commitNs }
    }

    fun commitActive(nowNs: Long) = nowNs < commitUntil
    val commitStickX get() = commitX
    val commitStickY get() = commitY

    companion object { const val NONE = -1 }
}
