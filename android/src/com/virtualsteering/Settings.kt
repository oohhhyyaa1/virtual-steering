package com.virtualsteering

import android.content.Context
import kotlin.math.abs
import kotlin.math.sign

/** Saved settings. Tuning values are kept separately for car and plane mode. */
class Settings(context: Context) {
    private val p = context.getSharedPreferences("settings", Context.MODE_PRIVATE)

    var mode: Int
        get() = p.getInt("mode", Protocol.MODE_CAR)
        set(v) = p.edit().putInt("mode", v).apply()

    var lastLink: String  // "usb", "wifi:<ip>", "bt:<address>"
        get() = p.getString("lastLink", "") ?: ""
        set(v) = p.edit().putString("lastLink", v).apply()

    // Pedals: pressure = contact size of the finger; slide = finger position on the pedal.
    var pedalPressure: Boolean
        get() = p.getBoolean("pedalPressure", true)
        set(v) = p.edit().putBoolean("pedalPressure", v).apply()
    var pressLight: Float   // finger contact size for a light press (pixels)
        get() = p.getFloat("pressLight", -1f)
        set(v) = p.edit().putFloat("pressLight", v).apply()
    var pressFirm: Float    // contact size for a firm press
        get() = p.getFloat("pressFirm", -1f)
        set(v) = p.edit().putFloat("pressFirm", v).apply()
    val pressureCalibrated get() = pressLight > 0 && pressFirm > pressLight

    private fun k(name: String) = (if (mode == Protocol.MODE_PLANE) "plane." else "car.") + name

    /** Car: wheel turn for full lock. Plane: bank for full aileron. */
    /** Kept separately for tilt and touch: a touch wheel can spin far past what you can tilt a phone. */
    private val rangeKey get() = k(if (touchSteering) "rangeTouch" else "range")
    var range: Float
        get() = p.getFloat(rangeKey, when {
            mode == Protocol.MODE_PLANE -> 45f
            touchSteering -> 270f   // 540° lock-to-lock, like a real car: finer control
            else -> 90f
        })
        set(v) = p.edit().putFloat(rangeKey, v).apply()
    /** Plane: forward/back tilt for full elevator. */
    var pitchRange: Float
        get() = p.getFloat(k("pitchRange"), 30f)
        set(v) = p.edit().putFloat(k("pitchRange"), v).apply()
    var deadzone: Float     // 0..0.2
        get() = p.getFloat(k("deadzone"), 0.03f)
        set(v) = p.edit().putFloat(k("deadzone"), v).apply()
    var expo: Float         // 0 = linear, 1 = very soft center
        get() = p.getFloat(k("expo"), if (mode == Protocol.MODE_PLANE) 0.3f else 0.2f)
        set(v) = p.edit().putFloat(k("expo"), v).apply()
    var invertPitch: Boolean
        get() = p.getBoolean(k("invertPitch"), false)
        set(v) = p.edit().putBoolean(k("invertPitch"), v).apply()

    var lastLinkName: String  // human-readable, e.g. "Bluetooth (MY-PC)"
        get() = p.getString("lastLinkName", "") ?: ""
        set(v) = p.edit().putString("lastLinkName", v).apply()

    /** true = steer with your finger on screen (touch wheel / touch stick) instead of tilting the phone. */
    var touchSteering: Boolean
        get() = p.getBoolean(k("touchSteering"), false)
        set(v) = p.edit().putBoolean(k("touchSteering"), v).apply()
    /** Car touch wheel: spring back to center when you let go. */
    var wheelSelfCenter: Boolean
        get() = p.getBoolean(k("wheelSelfCenter"), true)
        set(v) = p.edit().putBoolean(k("wheelSelfCenter"), v).apply()

    // ---------- feel ----------
    var rumbleOn: Boolean
        get() = p.getBoolean("rumbleOn", true)
        set(v) = p.edit().putBoolean("rumbleOn", v).apply()
    var rumbleStrength: Float   // 0.2..1.5
        get() = p.getFloat("rumbleStrength", 1f)
        set(v) = p.edit().putFloat("rumbleStrength", v).apply()
    /** Tilt smoothing 0..1: 0 = rawest / fastest, 1 = smoothest. Fast moves are never smoothed much (adaptive filter). */
    var smoothing: Float
        get() = p.getFloat("smoothing", 0.35f)
        set(v) = p.edit().putFloat("smoothing", v).apply()

    var autoReconnect: Boolean
        get() = p.getBoolean("autoReconnect", true)
        set(v) = p.edit().putBoolean("autoReconnect", v).apply()

    // ---------- layout (per mode) ----------
    /** Car: gas on the left, brake on the right. Plane: throttle on the right, brakes on the left. */
    var swapSides: Boolean
        get() = p.getBoolean(k("swapSides"), false)
        set(v) = p.edit().putBoolean(k("swapSides"), v).apply()
    /** Pedal / throttle width as a fraction of the screen width. */
    var pedalWidth: Float
        get() = p.getFloat(k("pedalWidth"), 0.19f)
        set(v) = p.edit().putFloat(k("pedalWidth"), v).apply()
    /** Height of the button row as a fraction of the screen height. */
    var buttonHeight: Float
        get() = p.getFloat(k("buttonHeight"), 0.15f)
        set(v) = p.edit().putFloat(k("buttonHeight"), v).apply()

    fun buttonShown(b: ButtonDef) = p.getBoolean(k("btn.${b.id}.shown"), b.shownByDefault)
    fun setButtonShown(b: ButtonDef, shown: Boolean) = p.edit().putBoolean(k("btn.${b.id}.shown"), shown).apply()
    fun buttonLabel(b: ButtonDef) = p.getString(k("btn.${b.id}.label"), null)?.takeIf { it.isNotBlank() } ?: b.label
    fun setButtonLabel(b: ButtonDef, label: String) = p.edit().putString(k("btn.${b.id}.label"), label.trim()).apply()

    /** Visible buttons for the current mode, in order, with the user's labels. */
    fun visibleButtons(): List<Pair<ButtonDef, String>> =
        Layouts.buttons(mode).filter { buttonShown(it) }.map { it to buttonLabel(it) }

    /** Deadzone + expo curve on a -1..1 value. */
    fun shape(x: Float): Float {
        val c = x.coerceIn(-1f, 1f)
        val dz = deadzone
        if (abs(c) <= dz) return 0f
        val v = (abs(c) - dz) / (1f - dz)
        val e = expo
        return sign(c) * ((1f - e) * v + e * v * v * v)
    }
}
