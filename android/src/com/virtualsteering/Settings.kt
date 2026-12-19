package com.virtualsteering

import android.content.Context
import kotlin.math.abs
import kotlin.math.sign

/** Saved settings. Tuning values are kept separately for car and plane mode. */
class Settings(context: Context) {
    private val p = context.getSharedPreferences("settings", Context.MODE_PRIVATE)

    /** Installed by F-Droid: it builds and signs its own copy, so updates from GitHub would not even install. */
    private val fromStore: Boolean = try {
        @Suppress("DEPRECATION")
        val by = if (android.os.Build.VERSION.SDK_INT >= 30) context.packageManager.getInstallSourceInfo(context.packageName).installingPackageName
                 else context.packageManager.getInstallerPackageName(context.packageName)
        by?.startsWith("org.fdroid") == true
    } catch (_: Exception) { false }

    var mode: Int
        get() = p.getInt("mode", Protocol.MODE_CAR)
        set(v) = p.edit().putInt("mode", v).apply()

    /** Pairing code typed by the user (see Pairing.kt); empty = not paired. Kept in the app's private storage. */
    var pairCode: String
        get() = p.getString("pairCode", "") ?: ""
        set(v) = p.edit().putString("pairCode", v).apply()
    /** Result of the last guided calibration (shown in the Steering Lab): hand shake in degrees, and when it was done. */
    var calibJitter: Float
        get() = p.getFloat(k("calibJitter"), -1f)
        set(v) = p.edit().putFloat(k("calibJitter"), v).apply()
    var calibAt: Long
        get() = p.getLong(k("calibAt"), 0L)
        set(v) = p.edit().putLong(k("calibAt"), v).apply()
    /** The 6-digit code typed by the user, waiting to be turned into a key when the PC answers with its salt. Cleared once it is. */
    var pairShortCode: String
        get() = p.getString("pairShortCode", "") ?: ""
        set(v) = p.edit().putString("pairShortCode", v).apply()
    /** The derived key (key id + secret, hex). Private storage; never logged. */
    var pairKeyHex: String
        get() = p.getString("pairKeyHex", "") ?: ""
        set(v) = p.edit().putString("pairKeyHex", v).apply()
    /** The key in use: the derived one, else a 32-letter code from an older PC. */
    fun pairKey(): Pairing.Key? = Pairing.fromHex(pairKeyHex) ?: pairCode.takeIf { it.isNotEmpty() }?.let { Pairing.parse(it) }
    val isPaired get() = pairKey() != null || pairShortCode.isNotEmpty()
    fun forgetPairing() { pairCode = ""; pairKeyHex = ""; pairShortCode = "" }

    var lastLink: String  // "usb", "wifi:<ip>", "bt:<address>"
        get() = p.getString("lastLink", "") ?: ""
        set(v) = p.edit().putString("lastLink", v).apply()

    // Pedals: pressure = contact size of the finger; slide = finger position on the pedal.
    var pedalPressure: Boolean
        get() = p.getBoolean("pedalPressure", true)
        set(v) = p.edit().putBoolean("pedalPressure", v).apply()
    /** The pressure-calibration prompt has been shown once (it is not repeated at every start). */
    var pressurePrompted: Boolean
        get() = p.getBoolean("pressurePrompted", false)
        set(v) = p.edit().putBoolean("pressurePrompted", v).apply()
    var pressLight: Float   // finger contact size for a light press (pixels)
        get() = p.getFloat("pressLight", -1f)
        set(v) = p.edit().putFloat("pressLight", v).apply()
    var pressFirm: Float    // contact size for a firm press
        get() = p.getFloat("pressFirm", -1f)
        set(v) = p.edit().putFloat("pressFirm", v).apply()
    val pressureCalibrated get() = pressLight > 0 && pressFirm > pressLight

    /**
     * Active game profile, announced by the PC (protocol v2). "general" uses the original 1.x keys, so nothing had to
     * be migrated; another profile stores its own copy under "p.<id>." and reads General's value until changed.
     */
    @Volatile var profileId = "general"

    private fun gk(name: String) = (when (mode) { Protocol.MODE_PLANE -> "plane."; Protocol.MODE_SHOOTER -> "shooter."; else -> "car." }) + name
    private fun k(name: String) = (if (profileId == "general") "" else "p.$profileId.") + gk(name)

    /** Car: wheel turn for full lock. Plane: bank for full aileron. */
    /** Kept separately for tilt and touch: a touch wheel can spin far past what you can tilt a phone. */
    private val rangeName get() = if (touchSteering) "rangeTouch" else "range"
    private val rangeKey get() = k(rangeName)
    var range: Float
        get() = p.getFloat(rangeKey, p.getFloat(gk(rangeName), when {
            mode == Protocol.MODE_PLANE -> 45f
            touchSteering -> 270f   // 540° lock-to-lock, like a real car: finer control
            else -> 90f
        }))
        set(v) = p.edit().putFloat(rangeKey, v).apply()
    /** Plane: forward/back tilt for full elevator. */
    var pitchRange: Float
        get() = p.getFloat(k("pitchRange"), p.getFloat(gk("pitchRange"), 30f))
        set(v) = p.edit().putFloat(k("pitchRange"), v).apply()
    var deadzone: Float     // 0..0.2
        get() = p.getFloat(k("deadzone"), p.getFloat(gk("deadzone"), if (mode == Protocol.MODE_SHOOTER) 0.08f else 0.03f))
        set(v) = p.edit().putFloat(k("deadzone"), v).apply()
    var expo: Float         // 0 = linear, 1 = very soft center
        get() = p.getFloat(k("expo"), p.getFloat(gk("expo"), if (mode == Protocol.MODE_PLANE) 0.3f else 0.2f))
        set(v) = p.edit().putFloat(k("expo"), v).apply()
    var invertPitch: Boolean
        get() = p.getBoolean(k("invertPitch"), p.getBoolean(gk("invertPitch"), false))
        set(v) = p.edit().putBoolean(k("invertPitch"), v).apply()

    var lastLinkName: String  // human-readable, e.g. "Bluetooth (MY-PC)"
        get() = p.getString("lastLinkName", "") ?: ""
        set(v) = p.edit().putString("lastLinkName", v).apply()

    /** true = steer with your finger on screen (touch wheel / touch stick) instead of tilting the phone. */
    var touchSteering: Boolean
        get() = p.getBoolean(k("touchSteering"), p.getBoolean(gk("touchSteering"), false))
        set(v) = p.edit().putBoolean(k("touchSteering"), v).apply()
    /** Car touch wheel: spring back to center when you let go. */
    var wheelSelfCenter: Boolean
        get() = p.getBoolean(k("wheelSelfCenter"), p.getBoolean(gk("wheelSelfCenter"), true))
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

    /** Response curve shape: 0 = expo (soft center), 1 = linear, 2 = aggressive (quick off center). Per mode/profile. */
    var curveType: Int
        get() = p.getInt(k("curveType"), p.getInt(gk("curveType"), 0))
        set(v) = p.edit().putInt(k("curveType"), v).apply()
    /** Slowly re-center tilt steering when resting near center. */
    var driftComp: Boolean
        get() = p.getBoolean("driftComp", true)
        set(v) = p.edit().putBoolean("driftComp", v).apply()

    /** Sensitivity presets: (range for tilt, deadzone, expo, smoothing). */
    fun applyPreset(which: Int) {
        val plane = mode == Protocol.MODE_PLANE
        val touch = touchSteering
        val (rng, dz, ex, sm) = when (which) {
            0 -> listOf(if (plane) 60f else if (touch) 450f else 120f, 0.02f, 0.35f, 0.45f)   // Precise
            1 -> listOf(if (plane) 45f else if (touch) 270f else 90f, 0.03f, 0.2f, 0.35f)     // Balanced
            else -> listOf(if (plane) 30f else if (touch) 180f else 60f, 0.05f, 0.0f, 0.2f)   // Arcade
        }
        range = rng; deadzone = dz; expo = ex; smoothing = sm
        curveType = if (which == 2) 2 else 0
    }

    // ---------- shooter (per profile) ----------
    /** Aim speed: how fast a swipe turns the camera. 1 = a 450 dp/s swipe gives full stick. */
    var aimSens: Float
        get() = p.getFloat(k("aimSens"), p.getFloat(gk("aimSens"), 1f))
        set(v) = p.edit().putFloat(k("aimSens"), v).apply()
    /** Smallest stick the phone sends while aiming, so the game's own dead zone doesn't swallow slow aim. */
    /** Vertical camera speed relative to horizontal (1 = same). Many people want less vertical than horizontal. */
    var aimSensY: Float
        get() = p.getFloat(k("aimSensY"), p.getFloat(gk("aimSensY"), 1f))
        set(v) = p.edit().putFloat(k("aimSensY"), v).apply()
    var aimBoost: Float
        get() = p.getFloat(k("aimBoost"), p.getFloat(gk("aimBoost"), 0.12f))
        set(v) = p.edit().putFloat(k("aimBoost"), v).apply()
    /** Camera speed while the AIM button is on, relative to aimSens. */
    var adsSens: Float
        get() = p.getFloat(k("adsSens"), p.getFloat(gk("adsSens"), 1f))
        set(v) = p.edit().putFloat(k("adsSens"), v).apply()
    /** true = the look area works like a stick (hold it off-center to keep turning), false = swipe. */
    var lookStick: Boolean
        get() = p.getBoolean(k("lookStick"), p.getBoolean(gk("lookStick"), false))
        set(v) = p.edit().putBoolean(k("lookStick"), v).apply()
    /** What the game uses inside its weapon wheel: previous / next item in a slot, next page (0 = none). May be LT / RT. */
    var wheelPrev: Int
        get() = p.getInt(k("wheelPrev"), Protocol.D_LEFT)
        set(v) = p.edit().putInt(k("wheelPrev"), v).apply()
    var wheelNext: Int
        get() = p.getInt(k("wheelNext"), Protocol.D_RIGHT)
        set(v) = p.edit().putInt(k("wheelNext"), v).apply()
    var wheelPage: Int
        get() = p.getInt(k("wheelPage"), 0)
        set(v) = p.edit().putInt(k("wheelPage"), v).apply()
    /** Tap the wheel button to keep the wheel open, tap again to close (off = hold it). */
    var wheelLatch: Boolean
        get() = p.getBoolean(k("wheelLatch"), p.getBoolean(gk("wheelLatch"), false))
        set(v) = p.edit().putBoolean(k("wheelLatch"), v).apply()

    /** Small key badge on every control: 0 = auto (Xbox button, or the key when the PC sends keyboard), 1 = always Xbox, 2 = off. */
    var keyHints: Int
        get() = p.getInt("keyHints", 0)
        set(v) = p.edit().putInt("keyHints", v).apply()

    /** Revision of the built-in presets last applied, so reworked ones can be refreshed once. */
    var presetRev: Int
        get() = p.getInt(k("presetRev"), 0)
        set(v) = p.edit().putInt(k("presetRev"), v).apply()

    /** AIM button: tap to toggle (like mobile shooters) or hold. */
    var adsToggle: Boolean
        get() = p.getBoolean(k("adsToggle"), p.getBoolean(gk("adsToggle"), true))
        set(v) = p.edit().putBoolean(k("adsToggle"), v).apply()
    /** Second FIRE button above the move stick. */
    var leftFire: Boolean
        get() = p.getBoolean(k("leftFire"), p.getBoolean(gk("leftFire"), true))
        set(v) = p.edit().putBoolean(k("leftFire"), v).apply()

    // ---------- pedal tuning (per mode/profile) ----------
    var gasDeadzone: Float
        get() = p.getFloat(k("gasDeadzone"), p.getFloat(gk("gasDeadzone"), 0f))
        set(v) = p.edit().putFloat(k("gasDeadzone"), v).apply()
    var brakeDeadzone: Float
        get() = p.getFloat(k("brakeDeadzone"), p.getFloat(gk("brakeDeadzone"), 0f))
        set(v) = p.edit().putFloat(k("brakeDeadzone"), v).apply()
    /** Pedal response: 1 = linear, >1 = more travel for fine control at the start, <1 = quicker. */
    var gasCurve: Float
        get() = p.getFloat(k("gasCurve"), p.getFloat(gk("gasCurve"), 1f))
        set(v) = p.edit().putFloat(k("gasCurve"), v).apply()
    var brakeCurve: Float
        get() = p.getFloat(k("brakeCurve"), p.getFloat(gk("brakeCurve"), 1f))
        set(v) = p.edit().putFloat(k("brakeCurve"), v).apply()

    fun pedal(v: Float, dz: Float, curve: Float): Float {
        if (v <= dz) return 0f
        val n = ((v - dz) / (1f - dz)).coerceIn(0f, 1f)
        return Math.pow(n.toDouble(), curve.toDouble()).toFloat()
    }

    /** Speed-sensitive steering, 0..0.6: how much steering is reduced at high speed (needs game telemetry). */
    var speedSteer: Float
        get() = p.getFloat(k("speedSteer"), p.getFloat(gk("speedSteer"), 0f))
        set(v) = p.edit().putFloat(k("speedSteer"), v).apply()

    /** Cockpit mode: dims the utility buttons and hides the status line while driving. */
    var cockpitMode: Boolean
        get() = p.getBoolean("cockpitMode", false)
        set(v) = p.edit().putBoolean("cockpitMode", v).apply()

    /** Pure black backgrounds for AMOLED screens, where black pixels are off. */
    var amoled: Boolean
        get() = p.getBoolean("amoled", false)
        set(v) = p.edit().putBoolean("amoled", v).apply()

    /** The "star the project" note on the menu: gone for good once answered. */
    var starNoteDone: Boolean
        get() = p.getBoolean("starNoteDone", false)
        set(v) = p.edit().putBoolean("starNoteDone", v).apply()

    // Update check, see Updates.kt
    var checkUpdates: Boolean
        get() = p.getBoolean("checkUpdates", !fromStore)   // a store that installed the app also updates it
        set(v) = p.edit().putBoolean("checkUpdates", v).apply()
    var latestVersion: String
        get() = p.getString("latestVersion", "") ?: ""
        set(v) = p.edit().putString("latestVersion", v).apply()
    var updateCheckedAt: Long
        get() = p.getLong("updateCheckedAt", 0L)
        set(v) = p.edit().putLong("updateCheckedAt", v).apply()

    /** Custom dashboards live in their own keys (dashv1.*) so they never touch any existing setting. */
    val dashboards: DashboardRepository by lazy {
        DashboardRepository(object : KeyValueStore {
            override fun get(key: String): String? = p.getString("dashv1.$key", null)
            override fun put(key: String, value: String) { p.edit().putString("dashv1.$key", value).apply() }
            override fun remove(key: String) { p.edit().remove("dashv1.$key").apply() }
        })
    }

    /** Custom actions of the current game profile and mode (their own key, so no existing setting is touched). */
    fun actions(): ActionRepository = ActionRepository(object : KeyValueStore {
        override fun get(key: String): String? = p.getString(key, null)
        override fun put(key: String, value: String) { p.edit().putString(key, value).apply() }
        override fun remove(key: String) { p.edit().remove(key).apply() }
    }, k("actions.v1"))

    /** Voice race engineer settings of the current game profile (all modes share them). */
    fun voice(): VoiceStore = VoiceStore(object : KeyValueStore {
        override fun get(key: String): String? = p.getString(key, null)
        override fun put(key: String, value: String) { p.edit().putString(key, value).apply() }
        override fun remove(key: String) { p.edit().remove(key).apply() }
    }, (if (profileId == "general") "" else "p.$profileId.") + "voice.v1")

    /** The user's own vibration patterns and which event uses which (global, not per profile). */
    fun haptics(): HapticStore = HapticStore(object : KeyValueStore {
        override fun get(key: String): String? = p.getString(key, null)
        override fun put(key: String, value: String) { p.edit().putString(key, value).apply() }
        override fun remove(key: String) { p.edit().remove(key).apply() }
    })

    /** Head tracking settings (global; off by default). */
    fun head(): HeadStore = HeadStore(object : KeyValueStore {
        override fun get(key: String): String? = p.getString(key, null)
        override fun put(key: String, value: String) { p.edit().putString(key, value).apply() }
        override fun remove(key: String) { p.edit().remove(key).apply() }
    })

    /** Last good community catalogue (for offline use) and which community presets are installed. */
    var communityCatalogue: String
        get() = p.getString("community.catalogue", "") ?: ""
        set(v) = p.edit().putString("community.catalogue", v).apply()
    var communityInstalled: String
        get() = p.getString("community.installed", "") ?: ""
        set(v) = p.edit().putString("community.installed", v).apply()

    /** Dashboard units. */
    var mph: Boolean
        get() = p.getBoolean("mph", false)
        set(v) = p.edit().putBoolean("mph", v).apply()

    var autoReconnect: Boolean
        get() = p.getBoolean("autoReconnect", true)
        set(v) = p.edit().putBoolean("autoReconnect", v).apply()

    // ---------- layout (per mode) ----------
    /** Car: gas on the left, brake on the right. Plane: throttle on the right, brakes on the left. */
    var swapSides: Boolean
        get() = p.getBoolean(k("swapSides"), p.getBoolean(gk("swapSides"), false))
        set(v) = p.edit().putBoolean(k("swapSides"), v).apply()
    /** Pedal / throttle width as a fraction of the screen width. */
    var pedalWidth: Float
        get() = p.getFloat(k("pedalWidth"), p.getFloat(gk("pedalWidth"), 0.19f))
        set(v) = p.edit().putFloat(k("pedalWidth"), v).apply()
    /** Height of the button row as a fraction of the screen height. */
    var buttonHeight: Float
        get() = p.getFloat(k("buttonHeight"), p.getFloat(gk("buttonHeight"), 0.15f))
        set(v) = p.edit().putFloat(k("buttonHeight"), v).apply()

    /**
     * On-screen layout from the editor, per mode and profile: JSON {controlId: [x, y, w, h, opacity, rotation]},
     * all positions as fractions of the screen so a layout fits any phone. "" = the built-in layout.
     */
    var layout: String
        get() = p.getString(k("layout"), null) ?: p.getString(gk("layout"), "") ?: ""
        set(v) = p.edit().putString(k("layout"), v).apply()

    fun buttonShown(b: ButtonDef) = p.getBoolean(k("btn.${b.id}.shown"), p.getBoolean(gk("btn.${b.id}.shown"), b.shownByDefault))
    fun setButtonShown(b: ButtonDef, shown: Boolean) = p.edit().putBoolean(k("btn.${b.id}.shown"), shown).apply()
    /** Which Xbox button an on-screen button sends (games bind things differently; presets change this). */
    fun buttonBit(b: ButtonDef) = p.getInt(k("btn.${b.id}.bit"), p.getInt(gk("btn.${b.id}.bit"), b.bit))
    fun setButtonBit(b: ButtonDef, bit: Int) = p.edit().putInt(k("btn.${b.id}.bit"), bit).apply()

    /** Steering range for tilt or touch explicitly (presets set both). */
    fun rangeFor(touch: Boolean): Float {
        val name = if (touch) "rangeTouch" else "range"
        return p.getFloat(k(name), p.getFloat(gk(name), when {
            mode == Protocol.MODE_PLANE -> 45f
            touch -> 270f
            else -> 90f
        }))
    }
    fun setRangeFor(touch: Boolean, v: Float) = p.edit().putFloat(k(if (touch) "rangeTouch" else "range"), v).apply()

    /** Name of the preset last applied for this mode/profile ("" = none). */
    var activePreset: String
        get() = p.getString(k("activePreset"), "") ?: ""
        set(v) = p.edit().putString(k("activePreset"), v).apply()

    /** Raw storage for presets (JSON), shared across profiles. */
    fun presetStore(key: String): String = p.getString("presets.$key", "") ?: ""
    fun setPresetStore(key: String, v: String) = p.edit().putString("presets.$key", v).apply()

    fun buttonLabel(b: ButtonDef) = (p.getString(k("btn.${b.id}.label"), null) ?: p.getString(gk("btn.${b.id}.label"), null))?.takeIf { it.isNotBlank() } ?: b.label
    fun setButtonLabel(b: ButtonDef, label: String) = p.edit().putString(k("btn.${b.id}.label"), label.trim()).apply()

    /** Visible buttons for the current mode, in order, with the user's labels. */
    fun visibleButtons(): List<Pair<ButtonDef, String>> =
        Layouts.buttons(mode).filter { buttonShown(it) }.map { it to buttonLabel(it) }

    /** Deadzone + expo curve on a -1..1 value. */
    fun shape(x: Float): Float = FlightMath.shape(x, deadzone, expo, curveType)

    // ----- Flight (plane mode): each axis can be tuned on its own. Defaults keep the old behaviour. -----
    /** Pitch dead zone; negative = same as the roll / wheel dead zone (the old shared setting). */
    var pitchDeadzone: Float
        get() = p.getFloat(k("pitchDeadzone"), p.getFloat(gk("pitchDeadzone"), -1f))
        set(v) = p.edit().putFloat(k("pitchDeadzone"), v).apply()
    var invertRoll: Boolean
        get() = p.getBoolean(k("invertRoll"), p.getBoolean(gk("invertRoll"), false))
        set(v) = p.edit().putBoolean(k("invertRoll"), v).apply()
    var rudderSens: Float
        get() = p.getFloat(k("rudderSens"), p.getFloat(gk("rudderSens"), 1f))
        set(v) = p.edit().putFloat(k("rudderSens"), v).apply()
    var rudderDeadzone: Float
        get() = p.getFloat(k("rudderDeadzone"), p.getFloat(gk("rudderDeadzone"), 0f))
        set(v) = p.edit().putFloat(k("rudderDeadzone"), v).apply()
    var throttleCurve: Float
        get() = p.getFloat(k("throttleCurve"), p.getFloat(gk("throttleCurve"), 1f))
        set(v) = p.edit().putFloat(k("throttleCurve"), v).apply()
    fun shapePitch(x: Float): Float = FlightMath.shape(x, if (pitchDeadzone >= 0f) pitchDeadzone else deadzone, expo, curveType)
}
