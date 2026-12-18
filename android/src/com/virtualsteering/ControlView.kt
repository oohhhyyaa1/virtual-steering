package com.virtualsteering

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.BitmapShader
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RadialGradient
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface
import android.view.HapticFeedbackConstants
import android.view.MotionEvent
import android.view.View
import kotlin.math.max
import kotlin.math.min

/**
 * Full-screen driving / flying controls. The phone itself is the wheel or yoke (see [Tilt]);
 * this view adds analog pedals, throttle lever, rudder and buttons, and draws the live state.
 */
@SuppressLint("ViewConstructor")
class ControlView(
    context: Context,
    private val state: ControlState,
    private val tilt: Tilt,
    private val settings: Settings,
    private val onSettings: () -> Unit,
    private val onExit: () -> Unit,
    private val onDash: () -> Unit = {},
    private val onShot: () -> Unit = {},
    /** Label of the car <-> shooter switch for games that have both ("DRIVE" / "ON FOOT"), or null to hide it. */
    private val swapLabel: () -> String? = { null },
    private val onSwap: () -> Unit = {},
    /** Key names the PC sends (index = PC key action) while it is in keyboard mode, or null for a controller. */
    private val pcKeys: () -> Array<String>? = { null },
) : View(context) {

    enum class Kind { GAS, BRAKE, THROTTLE, RUDDER, BUTTON, CENTER, SETTINGS, DASH, SHOT, EXIT, WHEEL, MOVE, AIM, FIRE, ADS, SWAP }

    class Ctl(val kind: Kind, val label: String, val bit: Int = 0, val id: String = kind.name.lowercase()) {
        val rect = RectF()
        var opacity = 1f
        var rotation = 0f             // degrees, buttons only
        var block = false             // shooter: square block next to FIRE / AIM
        var wheel = false             // shooter: opens the game's radial menu
        @Volatile var value = 0f      // pedals / sliders
        @Volatile var pressed = false
        /** Set by every press, cleared once sent: a tap that starts and ends between two packets still counts. */
        @Volatile var tapped = false
        fun down(): Boolean { val t = tapped; tapped = false; return t || pressed }
        var bg: Shader? = null        // cached gradients, rebuilt on layout
        var fill: Shader? = null
    }

    private val dp = resources.displayMetrics.density
    private val plane get() = state.mode == Protocol.MODE_PLANE
    private val shooter get() = state.mode == Protocol.MODE_SHOOTER

    // Shooter: floating move stick (left), swipe-to-aim (right side and the FIRE button), sprint lock.
    private val moveOrigin = FloatArray(2)
    private val moveHome = FloatArray(2)
    @Volatile private var moveX = 0f
    @Volatile private var moveY = 0f
    @Volatile private var runLock = false
    @Volatile private var adsOn = false
    private val aimLast = HashMap<Int, FloatArray>()
    private val aimTime = HashMap<Int, Long>()   // pointer -> last move event time (ms)
    private val aimLock = Any()
    // Finger speed (px/s), measured from touch event timestamps so it doesn't depend on when packets go out.
    private var fingerVX = 0f; private var fingerVY = 0f
    @Volatile private var lastAimMove = 0L
    private var aimVX = 0f; private var aimVY = 0f
    // A flick faster than full stick can't be sent at once: the rest is played out right after, so the camera
    // turns as far as the finger moved. Seconds of full stick, capped.
    private var bankX = 0f; private var bankY = 0f
    private var lastAimTick = 0L
    private var clearBank = false
    // Only one finger steers the camera at a time (AIM wins over FIRE); other aim/fire fingers must not touch the shared
    // velocity and look state, and lifting them must not stop the camera.
    private var aimOwner = -1
    private val lookFrom = HashMap<Int, FloatArray>()   // stick-style look: where the finger went down
    @Volatile private var lookX = 0f
    @Volatile private var lookY = 0f

    // Weapon wheel: open while its button is held (or latched); the right stick then points at a slot.
    @Volatile private var wheelCtl: Ctl? = null
    private var wheelPid = -1                    // finger holding the wheel button, -1 = latched
    private val wheelPress = FloatArray(2)
    private val wheelFingers = HashMap<Int, String>()   // other fingers on the overlay: ring / PREV / NEXT / PAGE
    @Volatile private var wheelX = 0f
    @Volatile private var wheelY = 0f
    @Volatile private var wheelBits = 0
    private var wheelSlot = -1                   // slot under the finger (WheelMath), for the haptic tick
    // When the wheel button is let go the game picks the slot the stick points at. A real stick does not snap back in the
    // same instant, so the choice is held for a moment after release.
    @Volatile private var commitX = 0f
    @Volatile private var commitY = 0f
    @Volatile private var commitUntil = 0L
    private fun wheelR() = height * 0.29f
    private fun wheelCx() = width / 2f
    private fun wheelCy() = height * 0.60f
    private fun wheelKeys(): List<Triple<String, RectF, Int>> {
        val r = 34 * dp; val off = wheelR() + 42 * dp; val cx = wheelCx(); val cy = wheelCy()
        fun at(x: Float, y: Float) = RectF(x - r, y - r, x + r, y + r)
        val l = ArrayList<Triple<String, RectF, Int>>()
        if (settings.wheelPrev != 0) l += Triple("PREV", at(cx - off, cy), settings.wheelPrev)
        if (settings.wheelNext != 0) l += Triple("NEXT", at(cx + off, cy), settings.wheelNext)
        if (settings.wheelPage != 0) l += Triple("PAGE", at(cx + off, cy - 88 * dp), settings.wheelPage)
        return l
    }
    private fun openWheel(c: Ctl, pid: Int, x: Float, y: Float) {
        wheelPid = pid; wheelPress[0] = x; wheelPress[1] = y
        wheelX = 0f; wheelY = 0f; wheelBits = 0; wheelSlot = -1
        wheelFingers.clear()
        wheelCtl = c
    }
    private fun closeWheel() { wheelCtl = null; wheelPid = -1; wheelFingers.clear(); wheelBits = 0; wheelX = 0f; wheelY = 0f; wheelSlot = -1 }
    /** Points the stick along (dx, dy) once the finger is [min] px away; a tiny move keeps the last choice. */
    private fun pointWheel(dx: Float, dy: Float, min: Float) {
        val len = kotlin.math.hypot(dx, dy)
        if (len < min) return
        wheelX = dx / len; wheelY = -dy / len
        val s = WheelMath.slot(dx, dy, min, wheelSlot)
        if (s >= 0 && s != wheelSlot) {
            if (wheelSlot >= 0) performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP)   // a tick for each slot passed
            wheelSlot = s
        }
    }
    private fun updateWheelBits() {
        var b = 0
        for ((name, _, bit) in wheelKeys()) if (wheelFingers.containsValue(name)) b = b or bit
        wheelBits = b
    }
    /** A new finger while the wheel is open. True = the overlay took it. */
    private fun wheelDown(pid: Int, x: Float, y: Float): Boolean {
        val w = wheelCtl ?: return false
        if (w.rect.contains(x, y) && wheelPid == -1) { closeWheel(); return true }
        val key = wheelKeys().firstOrNull { it.second.contains(x, y) }
        val dx = x - wheelCx(); val dy = y - wheelCy()
        if (key != null) { wheelFingers[pid] = key.first; performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP) }
        else if (kotlin.math.hypot(dx, dy) < wheelR() * 1.15f) { wheelFingers[pid] = "ring"; pointWheel(dx, dy, wheelR() * 0.2f) }
        else return hit(x, y)?.kind != Kind.MOVE   // walking still works, everything else waits
        updateWheelBits()
        return true
    }
    private fun stickR() = 56 * dp
    @Volatile private var controls = listOf<Ctl>()
    private val byPointer = HashMap<Int, Ctl>()
    private val pedalFilters = HashMap<Ctl, PedalFilter>()
    private val dragStart = HashMap<Int, Pair<Float, Float>>()  // pointer -> (start y, start value) for the throttle lever
    /** Status line, re-read every frame (connection, ping, rumble). */
    var status: () -> String = { "" }
    /** Car speed from game telemetry (m/s), or null when the game doesn't send it. */
    var speedMps: () -> Float? = { null }
    private var statusY = 0f

    // Touch steering (instead of the gyro): car = turn the on-screen wheel, plane = drag a virtual stick.
    @Volatile private var touchSteer = 0f   // degrees, same units as Tilt.wheelDeg
    @Volatile private var touchPitch = 0f   // degrees, same units as Tilt.pitchDeg
    private val wheelLast = HashMap<Int, FloatArray>()  // pointer -> (start x, start y, last finger angle)
    private val touchMode get() = settings.touchSteering
    private fun steerDeg() = if (touchMode) touchSteer else tilt.wheelDeg
    private fun pitchDeg() = if (touchMode) touchPitch else tilt.pitchDeg
    private fun angleOf(x: Float, y: Float) =
        Math.toDegrees(kotlin.math.atan2((y - center.centerY()).toDouble(), (x - center.centerX()).toDouble())).toFloat()
    private val center = RectF()        // free area between the side controls, for the wheel / yoke
    private var background: Shader? = null
    private var metal: Shader? = null   // wheel spokes
    private var column: Shader? = null  // yoke column
    private var hubShader: Shader? = null
    private var centerGlow: Shader? = null
    private var dots: Shader? = null    // fine dot-grid texture on panels

    private fun dotTile(): android.graphics.Bitmap {
        val s = (10 * dp).toInt().coerceAtLeast(4)
        val b = android.graphics.Bitmap.createBitmap(s, s, android.graphics.Bitmap.Config.ARGB_8888)
        Canvas(b).drawCircle(s / 2f, s / 2f, 0.9f * dp, Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(14, 255, 255, 255) })
        return b
    }

    // ---------- layout ----------
    private fun buildControls(w: Int, h: Int) {
        tilt.plane = plane
        val list = ArrayList<Ctl>()
        val m = 14 * dp
        val gap = 8 * dp
        val btnH = h * settings.buttonHeight
        val pedalW = w * settings.pedalWidth
        val swap = settings.swapSides

        // Top row: the user's buttons
        val visible = settings.visibleButtons()
        val buttons = visible.filter { !shooter || it.first.slot == 0 }.map { (def, label) ->
            Ctl(Kind.BUTTON, label, settings.buttonBit(def), "btn." + def.id).apply { wheel = shooter && def.wheel } }
        if (buttons.isNotEmpty()) {
            val bw = (w - 2 * m - gap * (buttons.size - 1)) / buttons.size
            buttons.forEachIndexed { i, b -> val l = m + i * (bw + gap); b.rect.set(l, m, l + bw, m + btnH) }
        }
        list += buttons
        val rowBottom = if (buttons.isEmpty()) m else m + btnH

        // Utility row
        val uw = 88 * dp
        val uh = 40 * dp
        val uy = rowBottom + 10 * dp
        val cx = w / 2f
        val ux = m   // left-aligned: the status line gets the right side
        list += Ctl(Kind.CENTER, "CENTER").apply { rect.set(ux, uy, ux + uw, uy + uh) }
        list += Ctl(Kind.SETTINGS, "SETTINGS").apply { rect.set(ux + (uw + gap), uy, ux + (uw + gap) + uw, uy + uh) }
        list += Ctl(Kind.DASH, "DASHBOARD").apply { rect.set(ux + (uw + gap) * 2, uy, ux + (uw + gap) * 2 + uw, uy + uh) }
        list += Ctl(Kind.SHOT, "SHOT").apply { rect.set(ux + (uw + gap) * 3, uy, ux + (uw + gap) * 3 + uw, uy + uh) }
        list += Ctl(Kind.EXIT, "EXIT").apply { rect.set(ux + (uw + gap) * 4, uy, ux + (uw + gap) * 4 + uw, uy + uh) }
        swapLabel()?.let { lbl -> list += Ctl(Kind.SWAP, lbl).apply { rect.set(ux + (uw + gap) * 5, uy, ux + (uw + gap) * 5 + uw, uy + uh) } }
        statusY = uy + uh / 2f + 5 * dp

        // Side controls
        val sideTop = uy + uh + 12 * dp
        val left = RectF(m, sideTop, m + pedalW, h - m)
        val right = RectF(w - m - pedalW, sideTop, w - m, h - m)
        if (shooter) {
            buildShooter(list, visible.filter { it.first.slot != 0 }, w, h, sideTop, m)
        } else if (plane) {
            val (throttleR, brakeR) = if (swap) right to left else left to right
            list += Ctl(Kind.THROTTLE, "THROTTLE").apply { rect.set(throttleR) }
            list += Ctl(Kind.BRAKE, "BRAKES").apply { rect.set(brakeR) }
            val rudderH = h * 0.15f
            list += Ctl(Kind.RUDDER, "RUDDER").apply { rect.set(left.right + m, h - m - rudderH, right.left - m, h - m) }
            center.set(left.right + m, sideTop, right.left - m, h - m - rudderH - 8 * dp)
        } else if (settings.touchSteering) {
            // One thumb steers, the other works both pedals: wheel on one side, brake + gas together on the other.
            val pw = pedalW * 0.85f
            val inner: RectF; val outer: RectF
            if (swap) {   // pedals on the left, wheel on the right
                outer = RectF(m, sideTop, m + pw, h - m)
                inner = RectF(outer.right + gap, sideTop, outer.right + gap + pw, h - m)
                center.set(inner.right + m, sideTop, w - m, h - m)
            } else {      // wheel on the left, pedals on the right
                outer = RectF(w - m - pw, sideTop, w - m, h - m)
                inner = RectF(outer.left - gap - pw, sideTop, outer.left - gap, h - m)
                center.set(m, sideTop, inner.left - m, h - m)
            }
            list += Ctl(Kind.GAS, "GAS").apply { rect.set(outer) }     // gas on the outside edge, like a real car
            list += Ctl(Kind.BRAKE, "BRAKE").apply { rect.set(inner) }
        } else {
            val (gasR, brakeR) = if (swap) left to right else right to left
            list += Ctl(Kind.GAS, "GAS").apply { rect.set(gasR) }
            list += Ctl(Kind.BRAKE, "BRAKE").apply { rect.set(brakeR) }
            center.set(left.right + m, sideTop, right.left - m, h - m)
        }

        // Editor overrides (normalized) replace the computed positions.
        applyLayout(list, w, h)
        if (settings.cockpitMode) for (c in list) if (c.kind == Kind.CENTER || c.kind == Kind.SETTINGS || c.kind == Kind.DASH || c.kind == Kind.SHOT || c.kind == Kind.EXIT)
            c.opacity = minOf(c.opacity, 0.3f)

        for (c in list) {
            val isBtn = c.kind == Kind.BUTTON
            c.bg = LinearGradient(0f, c.rect.top, 0f, c.rect.bottom,
                if (Ui.amoled) Color.BLACK else if (isBtn) Color.rgb(30, 35, 44) else Color.rgb(24, 28, 36),
                if (Ui.amoled) Color.BLACK else if (isBtn) Color.rgb(19, 22, 28) else Color.rgb(13, 15, 20), Shader.TileMode.CLAMP)
            c.fill = when (c.kind) {
                // gauge glow: bright at the level line, fading toward the bottom
                Kind.GAS -> LinearGradient(0f, c.rect.top, 0f, c.rect.bottom,
                    Color.argb(235, 124, 255, 107), Color.argb(60, 40, 160, 60), Shader.TileMode.CLAMP)
                Kind.BRAKE -> LinearGradient(0f, c.rect.top, 0f, c.rect.bottom,
                    Color.argb(235, 255, 65, 75), Color.argb(60, 150, 20, 30), Shader.TileMode.CLAMP)
                else -> LinearGradient(c.rect.left, 0f, c.rect.right, 0f, Ui.ACCENT, Ui.ACCENT_DARK, Shader.TileMode.CLAMP)
            }
        }
        // dusk sky -> deep navy, like a night-drive dashboard
        background = LinearGradient(0f, 0f, 0f, h.toFloat(),
            intArrayOf(Ui.BG_TOP, if (Ui.amoled) Color.BLACK else Color.rgb(12, 14, 18), Ui.BG_BOTTOM), floatArrayOf(0f, 0.45f, 1f), Shader.TileMode.CLAMP)
        val r = wheelRadius()
        centerGlow = RadialGradient(center.centerX(), center.centerY(), r * 1.6f,
            Color.argb(70, 36, 168, 255), Color.argb(0, 36, 168, 255), Shader.TileMode.CLAMP)
        metal = LinearGradient(0f, center.centerY() - r * 0.13f, 0f, center.centerY() + r * 0.13f,
            intArrayOf(Color.rgb(205, 214, 228), Color.rgb(110, 122, 140), Color.rgb(52, 60, 74)), null, Shader.TileMode.CLAMP)
        column = LinearGradient(center.centerX() - r * 0.07f, 0f, center.centerX() + r * 0.07f, 0f,
            intArrayOf(Color.rgb(30, 38, 52), Color.rgb(140, 152, 170), Color.rgb(30, 38, 52)), null, Shader.TileMode.CLAMP)
        hubShader = RadialGradient(center.centerX(), center.centerY() - r * 0.08f, r * 0.32f,
            Color.rgb(40, 54, 76), Color.rgb(9, 13, 20), Shader.TileMode.CLAMP)
        dots = BitmapShader(dotTile(), Shader.TileMode.REPEAT, Shader.TileMode.REPEAT)

        // Touch steering: the whole free center area is the wheel / stick. Added last so other controls win.
        if (settings.touchSteering && !shooter) list += Ctl(Kind.WHEEL, "").apply { rect.set(center) }
        else { touchSteer = 0f; touchPitch = 0f }

        // Keep the throttle position across relayouts
        controls.firstOrNull { it.kind == Kind.THROTTLE }?.let { old ->
            list.firstOrNull { it.kind == Kind.THROTTLE }?.value = old.value
        }
        controls = list
    }

    /** Shooter: FIRE cluster bottom-right, move stick bottom-left, the rest of the right side is the aim pad. */
    private fun buildShooter(list: ArrayList<Ctl>, extra: List<Pair<ButtonDef, String>>, w: Int, h: Int, top: Float, m: Float) {
        val bottom = h - m
        val avail = bottom - top
        val fr = min(56 * dp, avail * 0.25f)   // half sizes: FIRE, the action blocks, AIM
        val br = fr * 0.62f
        val ar = br * 1.1f
        val g = 8 * dp
        val fx = w - m - fr - 4 * dp; val fy = bottom - fr - 4 * dp
        fun block(c: Ctl, x: Float, y: Float, r: Float) = c.apply { rect.set(x - r, y - r, x + r, y + r); block = true }
        list += block(Ctl(Kind.FIRE, "FIRE", id = "fire"), fx, fy, fr)
        val ax = fx - fr - ar - g; val ay = fy + fr - ar
        list += block(Ctl(Kind.ADS, "AIM", id = "ads"), ax, ay, ar)
        val spots = listOf(
            floatArrayOf(fx + fr - br, fy - fr - br - g),         // above FIRE
            floatArrayOf(ax - ar - br - g, fy + fr - br),         // left of AIM
            floatArrayOf(ax + ar - br, ay - ar - br - g),         // above AIM
        )
        val split = w * 0.42f
        var spot = 0
        for ((def, label) in extra) {
            val c = Ctl(Kind.BUTTON, label, settings.buttonBit(def), "btn." + def.id)
            if (def.slot == 1 && spot < spots.size) { block(c, spots[spot][0], spots[spot][1], br); spot++ }
            else if (def.slot == 2) c.rect.set(m, top + 8 * dp, m + 92 * dp, top + 52 * dp)
            else continue
            list += c
        }
        if (settings.leftFire) list += block(Ctl(Kind.FIRE, "FIRE", id = "fire_left"), split - 56 * dp, top + 48 * dp, 40 * dp)
        moveHome[0] = m + (split - m) * 0.45f; moveHome[1] = top + avail * 0.64f
        moveOrigin[0] = moveHome[0]; moveOrigin[1] = moveHome[1]
        center.set(split, top, w - m, bottom)
        // zones last, so every button on top of them wins the touch
        list += Ctl(Kind.MOVE, "", id = "move").apply { rect.set(m, top, split, bottom) }
        list += Ctl(Kind.AIM, "", id = "aim").apply { rect.set(split, top, w - m, bottom) }
    }

    // ---------- layout editor ----------
    private fun applyLayout(list: List<Ctl>, w: Int, h: Int) {
        val json = settings.layout
        if (json.isEmpty()) return
        try {
            val o = org.json.JSONObject(json)
            fun put(r: RectF, a: org.json.JSONArray) = r.set(a.getDouble(0).toFloat() * w, a.getDouble(1).toFloat() * h,
                (a.getDouble(0) + a.getDouble(2)).toFloat() * w, (a.getDouble(1) + a.getDouble(3)).toFloat() * h)
            o.optJSONArray("wheel")?.let { put(center, it) }
            for (c in list) {
                val a = o.optJSONArray(c.id) ?: continue
                put(c.rect, a)
                c.opacity = a.optDouble(4, 1.0).toFloat().coerceIn(0.15f, 1f)
                c.rotation = a.optDouble(5, 0.0).toFloat()
            }
        } catch (_: Exception) { }
    }

    /** Current positions of everything, as layout JSON. */
    private fun layoutJson(): String {
        val o = org.json.JSONObject()
        val w = width.toFloat(); val h = height.toFloat()
        fun arr(r: RectF, op: Float = 1f, rot: Float = 0f) = org.json.JSONArray().apply {
            put((r.left / w).toDouble()); put((r.top / h).toDouble()); put((r.width() / w).toDouble()); put((r.height() / h).toDouble())
            put(op.toDouble()); put(rot.toDouble())
        }
        o.put("wheel", arr(center))
        for (c in controls) if (c.kind != Kind.WHEEL) o.put(c.id, arr(c.rect, c.opacity, c.rotation))
        return o.toString()
    }

    @Volatile var editing = false; private set
    private var selected: Ctl? = null
    private var selWheel = false                 // the wheel/yoke area is selected
    private var dragMode = 0                     // 1 move, 2 resize
    private var dragX = 0f; private var dragY = 0f
    private val dragStartRect = RectF()
    private val undo = ArrayDeque<String>()
    private val redo = ArrayDeque<String>()
    private var snap = true
    private var guideX = -1f; private var guideY = -1f
    private val tools = ArrayList<Pair<String, RectF>>()

    fun startEditing() {
        editing = true
        undo.clear(); redo.clear()
        selected = null; selWheel = false
        releaseAll()
    }

    private fun snapshot() { undo.addLast(layoutJson()); if (undo.size > 50) undo.removeFirst(); redo.clear() }
    private fun restore(json: String) { settings.layout = json; buildControls(width, height); selected = null; selWheel = false }

    private fun editorTool(name: String) {
        val c = selected
        when (name) {
            "UNDO" -> undo.removeLastOrNull()?.let { redo.addLast(layoutJson()); restore(it) }
            "REDO" -> redo.removeLastOrNull()?.let { undo.addLast(layoutJson()); restore(it) }
            "SNAP" -> snap = !snap
            "FADE" -> if (c != null) { snapshot(); c.opacity = if (c.opacity <= 0.3f) 1f else c.opacity - 0.25f }
            "ROTATE" -> if (c != null && c.kind == Kind.BUTTON) { snapshot(); c.rotation = (c.rotation + 15f) % 360f }
            "HIDE" -> if (c != null && c.kind == Kind.BUTTON) {
                snapshot()
                Layouts.buttons(settings.mode).firstOrNull { "btn." + it.id == c.id }?.let { settings.setButtonShown(it, false) }
                settings.layout = layoutJson(); buildControls(width, height); selected = null
            }
            "RESET" -> { snapshot(); restore("") }
            "SAVE" -> { settings.layout = layoutJson(); editing = false; selected = null; selWheel = false; buildControls(width, height) }
        }
    }

    private fun editTouch(e: MotionEvent) {
        val x = e.x; val y = e.y
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                tools.firstOrNull { it.second.contains(x, y) }?.let { editorTool(it.first); dragMode = 0; return }
                val sel = selected
                val selR = sel?.rect ?: if (selWheel) center else null
                if (selR != null && kotlin.math.hypot(x - selR.right, y - selR.bottom) < 28 * dp) { snapshot(); dragMode = 2 }
                else {
                    val hitC = controls.lastOrNull { it.kind != Kind.WHEEL && it.rect.contains(x, y) }
                    selected = hitC
                    selWheel = hitC == null && center.contains(x, y)
                    dragMode = if (hitC != null || selWheel) { snapshot(); 1 } else 0
                }
                dragX = x; dragY = y
                (selected?.rect ?: if (selWheel) center else null)?.let { dragStartRect.set(it) }
            }
            MotionEvent.ACTION_MOVE -> {
                val r = selected?.rect ?: if (selWheel) center else return
                // Work from where the drag started, so snapping never swallows small finger movements.
                val dx = x - dragX; val dy = y - dragY
                r.set(dragStartRect)
                if (dragMode == 1) r.offset(dx, dy)
                else if (dragMode == 2) { r.right = max(r.left + 40 * dp, r.right + dx); r.bottom = max(r.top + 30 * dp, r.bottom + dy) }
                // snap to a 1% grid and show a guide when centered on the screen
                if (snap) {
                    val gx = width / 100f; val gy = height / 100f
                    val nl = Math.round(r.left / gx) * gx; val nt = Math.round(r.top / gy) * gy
                    if (dragMode == 1) r.offsetTo(nl, nt) else { r.right = Math.round(r.right / gx) * gx; r.bottom = Math.round(r.bottom / gy) * gy }
                }
                guideX = if (kotlin.math.abs(r.centerX() - width / 2f) < 6 * dp) width / 2f else -1f
                guideY = if (kotlin.math.abs(r.centerY() - height / 2f) < 6 * dp) height / 2f else -1f
                if (guideX > 0 && snap) r.offset(width / 2f - r.centerX(), 0f)
                if (selWheel) refreshWheelShaders()
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> { dragMode = 0; guideX = -1f; guideY = -1f }
        }
    }

    private fun refreshWheelShaders() {
        val r = wheelRadius()
        centerGlow = RadialGradient(center.centerX(), center.centerY(), max(r, 1f) * 1.6f,
            Color.argb(70, 36, 168, 255), Color.argb(0, 36, 168, 255), Shader.TileMode.CLAMP)
        metal = LinearGradient(0f, center.centerY() - r * 0.13f, 0f, center.centerY() + r * 0.13f,
            intArrayOf(Color.rgb(205, 214, 228), Color.rgb(110, 122, 140), Color.rgb(52, 60, 74)), null, Shader.TileMode.CLAMP)
        hubShader = RadialGradient(center.centerX(), center.centerY() - r * 0.08f, max(r, 1f) * 0.32f,
            Color.rgb(40, 54, 76), Color.rgb(9, 13, 20), Shader.TileMode.CLAMP)
        column = LinearGradient(center.centerX() - r * 0.07f, 0f, center.centerX() + r * 0.07f, 0f,
            intArrayOf(Color.rgb(30, 38, 52), Color.rgb(140, 152, 170), Color.rgb(30, 38, 52)), null, Shader.TileMode.CLAMP)
    }

    private fun drawEditor(cv: Canvas) {
        // dim + grid hint
        fill.color = Color.argb(70, 0, 0, 0); cv.drawRect(0f, 0f, width.toFloat(), height.toFloat(), fill)
        stroke.strokeWidth = 1.5f * dp
        for (c in controls) if (c.kind != Kind.WHEEL) {
            stroke.color = if (c === selected) Ui.ACCENT else Color.argb(120, 255, 255, 255)
            cv.drawRect(c.rect, stroke)
        }
        stroke.color = if (selWheel) Ui.ACCENT else Color.argb(80, 255, 255, 255)
        cv.drawRect(center, stroke)
        (selected?.rect ?: if (selWheel) center else null)?.let { r ->
            drawGlow(cv, r, Ui.ACCENT, 0.6f)
            fill.color = Ui.ACCENT; cv.drawRect(r.right - 9 * dp, r.bottom - 9 * dp, r.right + 9 * dp, r.bottom + 9 * dp, fill)   // resize handle
            val sel = selected
            val info = if (sel != null) "${sel.label.ifEmpty { sel.id }}  ·  ${(sel.opacity * 100).toInt()}%  ·  ${sel.rotation.toInt()}°" else "WHEEL AREA"
            val infoY = if (r.top > 48 * dp) r.top - 8 * dp else r.bottom + 18 * dp
            label(cv, info, r.centerX(), infoY, width.toFloat(), 12f, Ui.ACCENT)
        }
        stroke.color = Ui.ACCENT; stroke.strokeWidth = 1f * dp
        if (guideX > 0) cv.drawLine(guideX, 0f, guideX, height.toFloat(), stroke)
        if (guideY > 0) cv.drawLine(0f, guideY, width.toFloat(), guideY, stroke)
        // toolbar
        val names = listOf("UNDO", "REDO", if (snap) "SNAP ON" else "SNAP OFF", "FADE", "ROTATE", "HIDE", "RESET", "SAVE")
        val bw = 84 * dp; val bh = 38 * dp; val gap = 6 * dp
        val total = names.size * bw + (names.size - 1) * gap
        var x = (width - total) / 2f
        val y = height - bh - 10 * dp
        tools.clear()
        for (n in names) {
            val r = RectF(x, y, x + bw, y + bh)
            tools += (if (n.startsWith("SNAP")) "SNAP" else n) to r
            fill.color = if (n == "SAVE") Ui.ACCENT_DARK else Color.argb(230, 13, 18, 28)
            cv.drawRect(r, fill)
            stroke.color = Color.argb(140, 36, 168, 255); stroke.strokeWidth = 1.2f * dp
            cv.drawRect(r, stroke)
            label(cv, n, r.centerX(), r.centerY() + 4 * dp, bw - 6 * dp, 11f)
            x += bw + gap
        }
        label(cv, "LAYOUT EDITOR · drag to move · corner dot to resize", width / 2f, 18 * dp, width.toFloat(), 12f, Ui.ACCENT)
    }

    private fun wheelRadius() = min(center.width(), center.height()) / 2f * 0.92f

    fun relayout() {
        releaseAll()
        if (!shooter) { adsOn = false; runLock = false }
        if (width > 0) buildControls(width, height)
        invalidate()
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) { releaseAll(); buildControls(w, h) }

    // ---------- output (called ~120x/s from the sender thread) ----------
    fun updateState() {
        if (editing) {
            state.steer = 0f; state.pitch = 0f; state.rudder = 0f; state.throttle = 0f; state.brake = 0f; state.buttons = 0; state.aimY = 0f
            return
        }
        if (shooter) { updateShooter(); return }
        state.aimY = 0f
        // Speed-sensitive steering: same wheel angle steers less at speed (only with real game speed data).
        val speed = if (plane) null else speedMps()
        val speedFactor = if (speed != null && settings.speedSteer > 0f) 1f - settings.speedSteer * (speed / 40f).coerceIn(0f, 1f) else 1f
        state.steer = settings.shape(steerDeg() / settings.range) * speedFactor
        var gas = 0f; var brake = 0f; var throttle = 0f; var rudder = 0f; var bits = 0
        for (c in controls) when (c.kind) {
            Kind.GAS -> gas = c.value
            Kind.BRAKE -> brake = c.value
            Kind.THROTTLE -> throttle = c.value
            Kind.RUDDER -> rudder = c.value
            Kind.BUTTON -> if (c.down()) bits = bits or c.bit
            else -> {}
        }
        if (bits and Protocol.RT != 0) { gas = 1f; throttle = 1f }
        if (bits and Protocol.LT != 0) brake = 1f
        if (plane) {
            val p = settings.shapePitch(pitchDeg() / settings.pitchRange)
            state.pitch = if (settings.invertPitch) -p else p
            if (settings.invertRoll) state.steer = -state.steer
            state.throttle = FlightMath.throttle(throttle, settings.throttleCurve)
            state.rudder = FlightMath.rudder(rudder, settings.rudderSens, settings.rudderDeadzone)
        } else {
            state.pitch = 0f
            state.throttle = settings.pedal(gas, settings.gasDeadzone, settings.gasCurve)
            state.rudder = 0f
        }
        state.brake = settings.pedal(brake, settings.brakeDeadzone, settings.brakeCurve)
        state.buttons = bits and Protocol.WIRE_BITS
    }

    private fun updateShooter() {
        state.pitch = moveY
        state.steer = moveX
        val tickNow = System.nanoTime()
        val dt = ((tickNow - lastAimTick) / 1e9f).coerceIn(0f, 0.05f)
        lastAimTick = tickNow
        wheelCtl?.let { w ->   // weapon wheel: the stick points at the slot, the camera stays put
            aimVX = 0f; aimVY = 0f; bankX = 0f; bankY = 0f
            w.tapped = false   // counted here; must not press again after the wheel closes
            val b = w.bit or wheelBits
            state.rudder = wheelX; state.aimY = wheelY
            state.throttle = if (b and Protocol.RT != 0) 1f else 0f
            state.brake = if (b and Protocol.LT != 0) 1f else 0f
            state.buttons = b and Protocol.WIRE_BITS
            return
        }
        val vx: Float; val vy: Float
        synchronized(aimLock) {
            if (clearBank) { bankX = 0f; bankY = 0f; clearBank = false }
            // finger resting (no move event for 50 ms) = stop turning
            if (System.nanoTime() - lastAimMove > 50_000_000L) { fingerVX = 0f; fingerVY = 0f }
            vx = fingerVX; vy = fingerVY
        }
        // Swipe speed -> stick: a moving finger turns the camera, a still finger stops it (feels like mobile shooters).
        val sens = settings.aimSens.coerceAtLeast(0.1f) * (if (adsOn) settings.adsSens else 1f)
        val full = 450f / sens
        // Curve the swipe as one vector, so slow diagonal aim keeps its direction.
        var nx: Float; var ny: Float
        var mag: Float
        if (settings.lookStick) {
            nx = lookX; ny = lookY
            mag = kotlin.math.hypot(nx, ny)
        } else {
            nx = vx / dp / full; ny = -vy / dp / full * settings.aimSensY   // vertical speed relative to horizontal
            mag = kotlin.math.hypot(nx, ny)
            if (mag > 1f) {
                bankX += (nx - nx / mag) * dt; bankY += (ny - ny / mag) * dt
            } else if (bankX != 0f || bankY != 0f) {
                val left = kotlin.math.hypot(bankX, bankY)
                if (nx * bankX + ny * bankY < 0f || left < 0.002f) { bankX = 0f; bankY = 0f }   // turned back: drop it
                else if (dt > 0f) {
                    val use = min(left, (1f - mag) * dt)
                    val ux = bankX / left; val uy = bankY / left
                    nx += ux * use / dt; ny += uy * use / dt
                    bankX -= ux * use; bankY -= uy * use
                    mag = kotlin.math.hypot(nx, ny)
                }
            }
            val b = kotlin.math.hypot(bankX, bankY)
            if (b > 0.25f) { bankX *= 0.25f / b; bankY *= 0.25f / b }
        }
        var out = aimCurve(mag)
        if (settings.lookStick) out *= sens.coerceAtMost(1f)
        val tx = if (mag > 0f) nx / mag * out else 0f
        val ty = if (mag > 0f) ny / mag * out else 0f
        val smooth = AimMath.alpha(dt, AimMath.OUTPUT_TAU)   // by time, so a 60 Hz sender feels the same as 120 Hz
        aimVX += smooth * (tx - aimVX); aimVY += smooth * (ty - aimVY)
        if (kotlin.math.abs(aimVX) < 0.01f) aimVX = 0f
        if (kotlin.math.abs(aimVY) < 0.01f) aimVY = 0f
        state.rudder = aimVX
        state.aimY = if (settings.invertPitch) -aimVY else aimVY
        var bits = 0; var fire = false
        for (c in controls) when (c.kind) {
            Kind.FIRE -> if (c.down()) fire = true
            Kind.BUTTON -> if (c.down()) bits = bits or c.bit
            else -> {}
        }
        if (runLock) Layouts.shooter.firstOrNull { it.id == "run" }?.let { bits = bits or settings.buttonBit(it) }
        state.throttle = if (fire || bits and Protocol.RT != 0) 1f else 0f
        state.brake = if (adsOn || bits and Protocol.LT != 0) 1f else 0f
        state.buttons = bits and Protocol.WIRE_BITS
        if (System.nanoTime() < commitUntil) { state.rudder = commitX; state.aimY = commitY; aimVX = 0f; aimVY = 0f }
    }

    /** Gentle acceleration (expo) plus a floor so slow aim gets past the game's own dead zone. */
    private fun aimCurve(v: Float) = AimMath.curve(v, settings.expo, settings.aimBoost)

    private fun trackMove(x: Float, y: Float) {
        val r = stickR()
        val dx = x - moveOrigin[0]; val dy = y - moveOrigin[1]
        val len = kotlin.math.hypot(dx, dy)
        // Sprint lock: push the stick well past the top of its ring.
        if (dy < -r * 1.7f && kotlin.math.abs(dx) < r * 1.1f) {
            if (!runLock) performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP)
            runLock = true
        } else if (runLock && dy > -r * 1.3f) runLock = false
        val k = if (len > r) r / len else 1f
        var nx = dx * k / r; var ny = -dy * k / r
        if (kotlin.math.hypot(nx, ny) < settings.deadzone) { nx = 0f; ny = 0f }
        moveX = nx; moveY = ny
    }

    // ---------- touch ----------
    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(e: MotionEvent): Boolean {
        if (editing) { editTouch(e); invalidate(); return true }
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                val i = e.actionIndex
                val id = e.getPointerId(i)
                if (wheelDown(id, e.getX(i), e.getY(i))) { invalidate(); return true }
                val c = hit(e.getX(i), e.getY(i)) ?: return true
                byPointer[id] = c
                if (c.wheel) openWheel(c, id, e.getX(i), e.getY(i))
                c.pressed = true
                c.tapped = true
                if (c.kind == Kind.THROTTLE) dragStart[id] = e.getY(i) to c.value
                if (c.kind == Kind.BUTTON || c.kind == Kind.CENTER) performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP)
                if (c.kind == Kind.CENTER) { tilt.center(); touchSteer = 0f; touchPitch = 0f }
                if (c.kind == Kind.WHEEL) wheelLast[id] = floatArrayOf(e.getX(i), e.getY(i), angleOf(e.getX(i), e.getY(i)))
                if (c.kind == Kind.AIM || c.kind == Kind.FIRE) {
                    if (c.kind == Kind.AIM || aimOwner == -1 || !byPointer.containsKey(aimOwner)) {
                        if (aimOwner != id) synchronized(aimLock) { fingerVX = 0f; fingerVY = 0f }   // new owner starts from rest
                        lookX = 0f; lookY = 0f
                        aimOwner = id
                    }
                    aimLast[id] = floatArrayOf(e.getX(i), e.getY(i)); aimTime[id] = e.eventTime
                    lookFrom[id] = floatArrayOf(e.getX(i), e.getY(i))
                    if (c.kind == Kind.AIM) synchronized(aimLock) { clearBank = true }   // touching again stops the camera
                }
                if (c.kind == Kind.FIRE) performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP)
                if (c.kind == Kind.ADS) { adsOn = if (settings.adsToggle) !adsOn else true; performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP) }
                if (c.kind == Kind.MOVE) {
                    runLock = false
                    val r = stickR()
                    moveOrigin[0] = e.getX(i).coerceIn(c.rect.left + r, c.rect.right - r)
                    moveOrigin[1] = e.getY(i).coerceIn(c.rect.top + r, c.rect.bottom - r * 0.5f)
                }
                track(c, e, i, first = true)
            }
            MotionEvent.ACTION_MOVE -> for (i in 0 until e.pointerCount) {
                val id = e.getPointerId(i)
                if (wheelCtl != null && id == wheelPid) pointWheel(e.getX(i) - wheelPress[0], e.getY(i) - wheelPress[1], 22 * dp)
                if (wheelFingers[id] == "ring") pointWheel(e.getX(i) - wheelCx(), e.getY(i) - wheelCy(), wheelR() * 0.2f)
                byPointer[id]?.let { track(it, e, i, first = false) }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP ->
                // FLAG_CANCELED (0x20): the system took this finger back (palm rejection etc.): don't fire its button
                release(e.getPointerId(e.actionIndex), fire = (e.flags and 0x20) == 0)
            MotionEvent.ACTION_CANCEL -> releaseAll()
        }
        invalidate()
        return true
    }

    private fun hit(x: Float, y: Float): Ctl? {
        val slop = 10 * dp
        return controls.firstOrNull { RectF(it.rect).apply { inset(-slop, -slop) }.contains(x, y) }
    }

    private fun track(c: Ctl, e: MotionEvent, i: Int, first: Boolean) {
        val r = c.rect
        when (c.kind) {
            Kind.GAS, Kind.BRAKE -> {
                val target = if (settings.pedalPressure && settings.pressureCalibrated) pressureAmount(e, i)
                             else slideAmount(r, e.getY(i))
                val f = pedalFilters.getOrPut(c) { PedalFilter() }
                if (first) f.reset()
                c.value = f.update(target, e.eventTime)   // median + time-based smoothing + hysteresis (PedalMath.kt)
            }
            Kind.THROTTLE -> {
                // Drag the lever relative to where you grabbed it, so touching it never makes the throttle jump.
                val (y0, v0) = dragStart[e.getPointerId(i)] ?: return
                c.value = (v0 + (y0 - e.getY(i)) / leverTravel(r)).coerceIn(0f, 1f)
            }
            Kind.RUDDER -> {
                val travel = r.width() / 2f - r.height() * 0.24f - 8 * dp
                c.value = ((e.getX(i) - r.centerX()) / travel).coerceIn(-1f, 1f)
            }
            Kind.MOVE -> trackMove(e.getX(i), e.getY(i))
            Kind.AIM, Kind.FIRE -> {
                val pid = e.getPointerId(i)
                if (pid != aimOwner) return   // a second aim/fire finger doesn't drive the camera
                if (settings.lookStick) {
                    val o = lookFrom[pid] ?: return
                    val lx = (e.getX(i) - o[0]) / (70 * dp); val ly = (o[1] - e.getY(i)) / (70 * dp)
                    val len = max(1f, kotlin.math.hypot(lx, ly))
                    if (kotlin.math.hypot(lx, ly) < 0.08f) { lookX = 0f; lookY = 0f } else { lookX = lx / len; lookY = ly / len }
                    return
                }
                val l = aimLast[pid] ?: return
                val x = e.getX(i); val y = e.getY(i); val t = e.eventTime
                val dt = (t - (aimTime[pid] ?: t)) / 1000f
                if (dt < 0.003f) return   // same frame: wait for the next event, keep the start point
                val k = if (dt > 0.06f) 1f else AimMath.alpha(dt, AimMath.FINGER_TAU)   // after a pause take the new speed as is, otherwise smooth by time
                synchronized(aimLock) {
                    fingerVX += k * ((x - l[0]) / dt - fingerVX)
                    fingerVY += k * ((y - l[1]) / dt - fingerVY)
                    lastAimMove = System.nanoTime()
                }
                l[0] = x; l[1] = y; aimTime[pid] = t
            }
            Kind.WHEEL -> {
                val g = wheelLast[e.getPointerId(i)] ?: return
                val x = e.getX(i); val y = e.getY(i)
                if (plane) {
                    // virtual stick: drag right = roll right, drag up = push forward (nose down)
                    // A long throw (about 3 cm at 100%) makes small corrections possible; the area used to set it, which was tiny.
                    val travel = max(wheelRadius() * 0.8f, 150 * dp)
                    touchSteer = ((x - g[0]) / travel).coerceIn(-1f, 1f) * settings.range
                    touchPitch = ((g[1] - y) / travel).coerceIn(-1f, 1f) * settings.pitchRange
                } else {
                    // turn the wheel by the change in finger angle around its center (works past 180° too)
                    val dist = kotlin.math.hypot(x - center.centerX(), y - center.centerY())
                    if (dist < wheelRadius() * 0.2f) return  // too close to the hub to tell the angle
                    val a = angleOf(x, y)
                    var d = a - g[2]
                    while (d > 180f) d -= 360f
                    while (d < -180f) d += 360f
                    g[2] = a
                    touchSteer = (touchSteer + d).coerceIn(-settings.range, settings.range)
                }
            }
            else -> {}
        }
    }

    /** Touch wheel / stick springs back to center when no finger is on it. Called every frame. */
    private fun springBack() {
        if (!touchMode || byPointer.values.any { it.kind == Kind.WHEEL }) return
        if (plane || settings.wheelSelfCenter) {
            touchSteer = if (kotlin.math.abs(touchSteer) < 0.5f) 0f else touchSteer * 0.78f
        }
        touchPitch = if (kotlin.math.abs(touchPitch) < 0.3f) 0f else touchPitch * 0.78f
    }

    /** Firmer press = flatter fingertip = bigger contact patch. Light touch gives 10%, calibrated firm press 100%. */
    private fun pressureAmount(e: MotionEvent, i: Int): Float {
        val size = touchSize(e, i)
        val n = ((size - settings.pressLight) / (settings.pressFirm - settings.pressLight)).coerceIn(0f, 1f)
        return 0.1f + 0.9f * n
    }

    private fun slideAmount(r: RectF, y: Float) = (1f - (y - r.top) / r.height()).coerceIn(0f, 1f)

    /**
     * The one place that returns every touch-driven input to its safe state. Used for ACTION_CANCEL, losing window focus,
     * detaching, resizing/rotating, editing and layout rebuilds. It also clears fingers that are tracked only by the weapon
     * wheel, aim or throttle (those are not in byPointer, so releasing byPointer alone left them stuck).
     */
    fun releaseAll() {
        byPointer.keys.toList().forEach { release(it, fire = false) }
        byPointer.clear()
        closeWheel()
        dragStart.clear(); wheelLast.clear(); aimLast.clear(); aimTime.clear(); lookFrom.clear(); pedalFilters.values.forEach { it.reset() }
        aimOwner = -1
        commitUntil = 0L   // an interruption must never leave a selection on the stick
        lookX = 0f; lookY = 0f
        synchronized(aimLock) { fingerVX = 0f; fingerVY = 0f; clearBank = true }
        if (!settings.adsToggle) adsOn = false
        for (c in controls) c.pressed = false
        invalidate()
    }

    override fun onWindowFocusChanged(hasWindowFocus: Boolean) {
        super.onWindowFocusChanged(hasWindowFocus)
        if (!hasWindowFocus) releaseAll()
    }

    override fun onDetachedFromWindow() {
        releaseAll()
        super.onDetachedFromWindow()
    }

    private fun release(pointerId: Int, fire: Boolean) {
        dragStart.remove(pointerId)
        wheelLast.remove(pointerId)
        aimLast.remove(pointerId); aimTime.remove(pointerId)
        lookFrom.remove(pointerId)
        if (pointerId == aimOwner) { aimOwner = -1; lookX = 0f; lookY = 0f }
        if (wheelFingers.remove(pointerId) != null) updateWheelBits()
        if (wheelCtl != null && pointerId == wheelPid) {
            if (settings.wheelLatch && fire) wheelPid = -1
            else {
                // Released normally with a slot chosen: keep that choice on the stick for a moment so the game can read it.
                if (fire && (wheelX != 0f || wheelY != 0f)) { commitX = wheelX; commitY = wheelY; commitUntil = System.nanoTime() + COMMIT_NS }
                closeWheel()
            }
        }
        val c = byPointer.remove(pointerId) ?: return
        if (byPointer.values.any { it === c }) return  // another finger still on it
        c.pressed = false
        when (c.kind) {
            Kind.GAS, Kind.BRAKE, Kind.RUDDER -> { c.value = 0f; pedalFilters[c]?.reset() }   // springs back
            Kind.MOVE -> if (runLock) { moveX = 0f; moveY = 1f } else { moveX = 0f; moveY = 0f; moveOrigin[0] = moveHome[0]; moveOrigin[1] = moveHome[1] }
            Kind.ADS -> if (!settings.adsToggle) adsOn = false
            Kind.SETTINGS -> if (fire) onSettings()
            Kind.EXIT -> if (fire) onExit()
            Kind.DASH -> if (fire) onDash()
            Kind.SHOT -> if (fire) onShot()
            Kind.SWAP -> if (fire) onSwap()
            else -> {}
        }
    }

    // ---------- drawing ----------
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val stroke = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeCap = Paint.Cap.ROUND }
    private val glow = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE }
    private val text = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.WHITE; textAlign = Paint.Align.CENTER }
    private val bold = Typeface.create(Typeface.DEFAULT, Typeface.BOLD)

    override fun onDraw(canvas: Canvas) {
        fill.shader = background
        canvas.drawRect(0f, 0f, width.toFloat(), height.toFloat(), fill)
        if (!Ui.amoled) {
            fill.shader = centerGlow
            canvas.drawCircle(center.centerX(), center.centerY(), wheelRadius() * 1.6f, fill)
        }
        fill.shader = null
        canvas.save()
        if (Ui.amoled && !editing) {   // creep by a pixel or two every minute, so fixed buttons don't burn in
            val step = (System.currentTimeMillis() / 60_000 % 8).toInt()
            canvas.translate(intArrayOf(0, 1, 2, 2, 2, 1, 0, 0)[step] * dp * 0.7f, intArrayOf(0, 0, 0, 1, 2, 2, 2, 1)[step] * dp * 0.7f)
        }
        if (!plane && !shooter) drawRoad(canvas)
        springBack()
        if (shooter) drawShooterBack(canvas) else if (plane) drawYoke(canvas) else drawWheel(canvas)
        for (c in controls) {
            val layered = c.opacity < 0.99f
            if (layered) canvas.saveLayerAlpha(null, (c.opacity * 255).toInt()) else canvas.save()
            if (c.rotation != 0f) canvas.rotate(c.rotation, c.rect.centerX(), c.rect.centerY())
            when (c.kind) {
                Kind.GAS, Kind.BRAKE -> drawPedal(canvas, c)
                Kind.THROTTLE -> drawThrottle(canvas, c)
                Kind.RUDDER -> drawRudder(canvas, c)
                Kind.BUTTON -> if (c.block) drawBlock(canvas, c, c.pressed, Ui.ACCENT) else drawButton(canvas, c)
                Kind.FIRE -> drawBlock(canvas, c, c.pressed, Ui.BRAKE)
                Kind.ADS -> drawBlock(canvas, c, adsOn, Ui.TEAL)
                Kind.MOVE -> drawMove(canvas, c)
                Kind.AIM -> drawAimPad(canvas, c)
                Kind.WHEEL -> drawTouchHint(canvas, c)
                else -> drawUtility(canvas, c)
            }
            canvas.restore()
        }
        if (editing) { drawEditor(canvas); canvas.restore(); postInvalidateOnAnimation(); return }
        if (wheelCtl != null) drawWeaponWheel(canvas)
        setText(12.5f, Ui.TEXT_DIM)
        text.textAlign = Paint.Align.RIGHT
        val st = if (settings.cockpitMode && !editing) "" else status()
        val room = width - 16 * dp - (controls.lastOrNull { it.kind == Kind.EXIT || it.kind == Kind.SWAP }?.rect?.right ?: 0f) - 34 * dp
        while (text.measureText(st) > room && text.textSize > 9 * dp) text.textSize -= 0.5f * dp
        canvas.drawText(st, width - 16 * dp, statusY, text)
        if (st.isNotEmpty()) {   // drawn status dot: green = healthy, orange = PC silent
            fill.shader = null
            fill.color = if (st.contains("not responding")) Ui.WARN else Color.rgb(124, 255, 107)
            canvas.drawCircle(width - 16 * dp - text.measureText(st) - 9 * dp, statusY - 4 * dp, 4 * dp, fill)
        }
        text.textAlign = Paint.Align.CENTER
        canvas.restore()
        postInvalidateOnAnimation()
    }

    private fun setText(sizeDp: Float, color: Int = Color.WHITE, isBold: Boolean = false) {
        text.textSize = sizeDp * dp
        text.color = color
        text.typeface = if (isBold) bold else Typeface.DEFAULT
    }

    /** Centered label that shrinks to fit the given width. */
    private fun label(cv: Canvas, s: String, x: Float, y: Float, maxW: Float, sizeDp: Float, color: Int = Color.WHITE, isBold: Boolean = true) {
        setText(sizeDp, color, isBold)
        while (text.measureText(s) > maxW && text.textSize > 9 * dp) text.textSize -= dp
        cv.drawText(s, x, y, text)
    }

    /** Glassy navy panel: gradient, dot grid, soft lavender rim. */
    private fun panel(cv: Canvas, c: Ctl) {
        fill.shader = c.bg
        cv.drawRect(c.rect, fill)
        if (!Ui.amoled) { fill.shader = dots; cv.drawRect(c.rect, fill) }
        fill.shader = null
        stroke.color = Color.argb(if (Ui.amoled) 78 else 42, 255, 255, 255); stroke.strokeWidth = 1.2f * dp
        cv.drawRect(c.rect, stroke)
    }

    /** Faint road receding toward the horizon behind the wheel. */
    private fun drawRoad(cv: Canvas) {
        val vx = center.centerX(); val vy = center.top + center.height() * 0.18f
        val bottom = height.toFloat()
        val spread = center.width() * 0.55f
        stroke.strokeWidth = 2 * dp
        stroke.color = Color.argb(40, 130, 150, 180)
        cv.drawLine(vx - 6 * dp, vy, vx - spread, bottom, stroke)
        cv.drawLine(vx + 6 * dp, vy, vx + spread, bottom, stroke)
        stroke.color = Color.argb(36, 255, 255, 255)
        var t = 0.08f
        while (t < 1f) {   // dashed centre line, dashes growing as they come closer
            val y1 = vy + (bottom - vy) * t
            val y2 = vy + (bottom - vy) * (t + 0.05f * (0.4f + t))
            cv.drawLine(vx, y1, vx, y2.coerceAtMost(bottom), stroke)
            t += 0.12f * (0.4f + t)
        }
    }

    private fun drawGlow(cv: Canvas, r: RectF, color: Int, amount: Float) {
        if (amount <= 0.01f) return
        glow.color = color
        glow.alpha = (120 + 135 * amount).toInt().coerceAtMost(255)
        glow.strokeWidth = 2 * dp
        glow.setShadowLayer(6 * dp + 18 * dp * amount, 0f, 0f, color)
        cv.drawRect(r, glow)
    }

    /** Pedal drawn like a dashboard gauge: a glow that rises with the amount, a bright level line, a big number. */
    private fun drawPedal(cv: Canvas, c: Ctl) {
        val r = c.rect
        val color = if (c.kind == Kind.GAS) Ui.GAS else Ui.BRAKE
        panel(cv, c)
        val top = r.bottom - r.height() * c.value
        if (c.value > 0.005f) {
            cv.save(); cv.clipRect(r.left, top, r.right, r.bottom)
            fill.shader = c.fill
            cv.drawRect(r, fill)
            fill.shader = null
            cv.restore()
            // bright level line with glow
            glow.color = color; glow.alpha = 255; glow.strokeWidth = 3 * dp
            glow.setShadowLayer(10 * dp, 0f, 0f, color)
            val inset = 4 * dp
            cv.drawLine(r.left + inset, top, r.right - inset, top, glow)
            // edge light on the screen-edge side, like the gauge in a car cluster
            val ex = if (r.centerX() > width / 2f) r.right - 2 * dp else r.left + 2 * dp
            glow.strokeWidth = 3 * dp
            cv.drawLine(ex, top, ex, r.bottom, glow)
            drawGlow(cv, r, color, c.value)
        }
        // label, big number, unit
        setText(13f, Ui.TEXT_DIM, true)
        text.letterSpacing = 0.2f
        cv.drawText(c.label, r.centerX(), r.top + 28 * dp, text)
        text.letterSpacing = 0f
        setText(46f, Color.WHITE, true)
        cv.drawText("${(c.value * 100).toInt()}", r.centerX(), r.centerY() + 14 * dp, text)
        setText(13f, Ui.TEXT_DIM)
        cv.drawText("percent", r.centerX(), r.centerY() + 36 * dp, text)
        val hint = if (settings.pedalPressure && settings.pressureCalibrated) "press harder = more" else "slide up = more"
        label(cv, hint, r.centerX(), r.bottom - 14 * dp, r.width() - 12 * dp, 11f, Ui.TEXT_DIM, false)
        badge(cv, if (c.kind == Kind.GAS) Protocol.RT else Protocol.LT, r.centerX(), r.top + 46 * dp, 17 * dp)
    }

    // ---------- key badges ----------
    /** Index of a button in the PC's key list (pc/src/Keyboard.h), for keyboard mode. */
    private fun keyAction(bit: Int) = when (bit) { Protocol.RT -> 6; Protocol.LT -> 7; else -> 8 + Integer.numberOfTrailingZeros(bit) }

    /**
     * Small sign of what a control sends: the Xbox button (A in green, LB, D-pad direction...) or, when the PC is in
     * keyboard mode, the key. Combos draw one after another. Centered on (cx, cy), [s] tall.
     */
    private fun badge(cv: Canvas, bits: Int, cx: Float, cy: Float, s: Float) {
        if (settings.keyHints == 2 || bits == 0) return
        val keys = if (settings.keyHints == 0) pcKeys() else null
        val single = BADGE_BITS.filter { bits and it != 0 }
        val gap = 3 * dp
        if (keys != null) {
            // Shooter triggers need a mouse, so the PC sends no key for them.
            val names = single.filter { !(shooter && (it == Protocol.RT || it == Protocol.LT)) }
                .mapNotNull { keys.getOrNull(keyAction(it)) }.filter { it.isNotEmpty() && it != "-" }
            if (names.isEmpty()) return
            chip(cv, names.joinToString("+"), cx, cy, s, Color.argb(235, 235, 238, 245), Color.rgb(20, 22, 28))
            return
        }
        fun w(b: Int) = if (b == Protocol.LB || b == Protocol.RB || b == Protocol.LT || b == Protocol.RT) s * 1.55f else s
        var x = cx - (single.sumOf { w(it).toDouble() }.toFloat() + gap * (single.size - 1)) / 2
        for (b in single) { val bw = w(b); xboxSign(cv, b, x + bw / 2, cy, s); x += bw + gap }
    }

    private fun chip(cv: Canvas, t: String, cx: Float, cy: Float, s: Float, bg: Int, fg: Int) {
        setText(s / dp * 0.62f, fg, true)
        val half = max(s * 0.6f, text.measureText(t) / 2 + s * 0.3f)
        fill.shader = null; fill.color = bg
        cv.drawRoundRect(cx - half, cy - s / 2, cx + half, cy + s / 2, s * 0.12f, s * 0.12f, fill)
        cv.drawText(t, cx, cy + s * 0.22f, text)
    }

    private fun xboxSign(cv: Canvas, b: Int, cx: Float, cy: Float, s: Float) {
        val r = s / 2
        val dark = Color.argb(235, 14, 16, 21); val light = Color.rgb(222, 227, 236); val ink = Color.rgb(20, 22, 28)
        fun disc() { fill.shader = null; fill.color = dark; cv.drawCircle(cx, cy, r, fill) }
        fun face(t: String, c: Int) {
            disc()
            stroke.color = c; stroke.strokeWidth = 1.3f * dp; cv.drawCircle(cx, cy, r - 0.7f * dp, stroke)
            setText(s / dp * 0.66f, c, true); cv.drawText(t, cx, cy + s * 0.235f, text)
        }
        when (b) {
            Protocol.A -> face("A", Color.rgb(120, 214, 90))
            Protocol.B -> face("B", Color.rgb(255, 96, 88))
            Protocol.X -> face("X", Color.rgb(84, 170, 255))
            Protocol.Y -> face("Y", Color.rgb(255, 205, 70))
            Protocol.LB -> chip(cv, "LB", cx, cy, s, light, ink)
            Protocol.RB -> chip(cv, "RB", cx, cy, s, light, ink)
            Protocol.LT -> chip(cv, "LT", cx, cy, s, light, ink)
            Protocol.RT -> chip(cv, "RT", cx, cy, s, light, ink)
            Protocol.L_THUMB -> face("L", light)   // stick clicks
            Protocol.R_THUMB -> face("R", light)
            Protocol.BACK -> {   // two overlapping windows, like the View button
                disc()
                stroke.color = light; stroke.strokeWidth = 1.2f * dp
                cv.drawRect(cx - r * 0.5f, cy - r * 0.45f, cx + r * 0.2f, cy + r * 0.15f, stroke)
                cv.drawRect(cx - r * 0.15f, cy - r * 0.1f, cx + r * 0.55f, cy + r * 0.5f, stroke)
            }
            Protocol.START -> {  // three lines, like the Menu button
                disc()
                stroke.color = light; stroke.strokeWidth = 1.4f * dp
                for (k in -1..1) cv.drawLine(cx - r * 0.45f, cy + k * r * 0.36f, cx + r * 0.45f, cy + k * r * 0.36f, stroke)
            }
            else -> {            // D-pad cross, pressed arm lit
                val a = s * 0.17f
                fill.shader = null; fill.color = Color.rgb(96, 104, 120)
                cv.drawRect(cx - a, cy - r, cx + a, cy + r, fill); cv.drawRect(cx - r, cy - a, cx + r, cy + a, fill)
                fill.color = Color.WHITE
                when (b) {
                    Protocol.D_UP -> cv.drawRect(cx - a, cy - r, cx + a, cy - a, fill)
                    Protocol.D_DOWN -> cv.drawRect(cx - a, cy + a, cx + a, cy + r, fill)
                    Protocol.D_LEFT -> cv.drawRect(cx - r, cy - a, cx - a, cy + a, fill)
                    Protocol.D_RIGHT -> cv.drawRect(cx + a, cy - a, cx + r, cy + a, fill)
                }
            }
        }
    }

    /** The weapon wheel over the dimmed controls: eight slots, the chosen one lit, and previous / next / page. */
    private fun drawWeaponWheel(cv: Canvas) {
        val w = wheelCtl ?: return
        val cx = wheelCx(); val cy = wheelCy(); val r = wheelR()
        fill.shader = null; fill.color = Color.argb(185, 6, 8, 12)
        cv.drawRect(0f, 0f, width.toFloat(), height.toFloat(), fill)
        controls.firstOrNull { it.kind == Kind.MOVE }?.let { drawMove(cv, it) }
        drawButton(cv, w, lit = true)
        val chosen = wheelX != 0f || wheelY != 0f
        val ang = Math.toDegrees(kotlin.math.atan2(-wheelY, wheelX).toDouble()).toFloat()
        val rm = r * 0.74f
        arcRect.set(cx - rm, cy - rm, cx + rm, cy + rm)
        stroke.strokeCap = Paint.Cap.BUTT; stroke.strokeWidth = r * 0.5f
        stroke.color = Color.argb(225, 30, 35, 44)
        for (k in 0 until 8) cv.drawArc(arcRect, k * 45f - 21.5f, 43f, false, stroke)
        // The lit part follows the finger instead of a fixed slot: games have different numbers of slots.
        if (chosen) { stroke.color = Ui.ACCENT; cv.drawArc(arcRect, ang - 21.5f, 43f, false, stroke) }
        stroke.strokeCap = Paint.Cap.ROUND
        fill.color = Color.rgb(16, 19, 25); cv.drawCircle(cx, cy, r * 0.42f, fill)
        label(cv, w.label, cx, cy - 2 * dp, r * 0.76f, 13f)
        label(cv, if (wheelPid == -1) "tap a slot" else "slide to a slot", cx, cy + 14 * dp, r * 0.76f, 10f, Ui.TEXT_DIM, false)
        for ((name, rect, bit) in wheelKeys()) {
            val on = wheelFingers.containsValue(name)
            fill.color = if (on) Ui.ACCENT_DARK else Color.argb(235, 24, 28, 36)
            cv.drawRect(rect, fill)
            stroke.color = if (on) Ui.ACCENT else Color.argb(90, 255, 255, 255); stroke.strokeWidth = 1.5f * dp
            cv.drawRect(rect, stroke)
            label(cv, name, rect.centerX(), rect.centerY(), rect.width() - 10 * dp, 12f)
            badge(cv, bit, rect.centerX(), rect.centerY() + 15 * dp, 14 * dp)
        }
    }

    private fun drawButton(cv: Canvas, c: Ctl, lit: Boolean = false) {
        val r = c.rect
        if (c.pressed || lit) {
            fill.shader = c.fill
            cv.drawRect(r, fill)
            fill.shader = null
            drawGlow(cv, r, Ui.ACCENT, 1f)
        } else panel(cv, c)
        if (settings.keyHints == 2) { label(cv, c.label, r.centerX(), r.centerY() + 5 * dp, r.width() - 12 * dp, 15f); return }
        val s = min(16 * dp, r.height() * 0.34f)
        label(cv, c.label, r.centerX(), r.centerY() - 1 * dp, r.width() - 10 * dp, 15f)
        badge(cv, c.bit, r.centerX(), r.centerY() + s * 0.5f + 5 * dp, s)
    }

    /** Square shooter button: dark glass, lit ring and fill while pressed / on. */
    private fun drawBlock(cv: Canvas, c: Ctl, on: Boolean, color: Int) {
        val r = c.rect; val cx = r.centerX(); val cy = r.centerY(); val rad0 = r.width() / 2
        fill.shader = null
        fill.color = if (on) color else if (Ui.amoled) Color.BLACK else Color.argb(200, 24, 28, 36)
        if (on) fill.alpha = 150
        cv.drawRect(r, fill)
        stroke.color = if (on) color else Color.argb(60, 255, 255, 255); stroke.strokeWidth = (if (on) 2.5f else 1.4f) * dp
        if (on) stroke.setShadowLayer(12 * dp, 0f, 0f, color)
        cv.drawRect(r, stroke)
        stroke.clearShadowLayer()
        if (c.kind == Kind.FIRE) {   // small crosshair above the label
            stroke.color = if (on) Color.WHITE else color; stroke.strokeWidth = 2 * dp
            val s = rad0 * 0.22f; val y0 = cy - rad0 * 0.22f
            cv.drawCircle(cx, y0, s, stroke)
            cv.drawLine(cx - s * 1.7f, y0, cx - s * 0.6f, y0, stroke); cv.drawLine(cx + s * 0.6f, y0, cx + s * 1.7f, y0, stroke)
            label(cv, c.label, cx, cy + rad0 * 0.36f, rad0 * 1.6f, if (rad0 > 45 * dp) 15f else 12f)
            badge(cv, Protocol.RT, cx, cy + rad0 * 0.64f, min(15 * dp, rad0 * 0.36f))
        } else {
            val hints = settings.keyHints != 2
            label(cv, c.label, cx, cy + (if (hints) 0f else 4.5f * dp), rad0 * 1.7f, 12f)
            badge(cv, if (c.kind == Kind.ADS) Protocol.LT else c.bit, cx, cy + rad0 * 0.45f, min(15 * dp, rad0 * 0.46f))
        }
    }

    /** Faint crosshair in the aim area. */
    private fun drawShooterBack(cv: Canvas) {
        val cx = center.left + center.width() * 0.3f; val cy = center.top + center.height() * 0.42f
        stroke.color = Color.argb(34, 255, 255, 255); stroke.strokeWidth = 1.5f * dp
        val s = 22 * dp
        cv.drawCircle(cx, cy, s, stroke)
        cv.drawLine(cx - s * 2, cy, cx - s * 1.3f, cy, stroke); cv.drawLine(cx + s * 1.3f, cy, cx + s * 2, cy, stroke)
        cv.drawLine(cx, cy - s * 2, cx, cy - s * 1.3f, stroke); cv.drawLine(cx, cy + s * 1.3f, cx, cy + s * 2, stroke)
    }

    private fun drawMove(cv: Canvas, c: Ctl) {
        val r = stickR(); val ox = moveOrigin[0]; val oy = moveOrigin[1]
        val active = c.pressed || runLock
        fill.shader = null
        fill.color = Color.argb(if (active) 70 else 40, 255, 255, 255)
        cv.drawCircle(ox, oy, r, fill)
        stroke.color = Color.argb(if (active) 120 else 60, 255, 255, 255); stroke.strokeWidth = 1.5f * dp
        cv.drawCircle(ox, oy, r, stroke)
        // sprint-lock target above the ring
        val ly = oy - r * 1.95f
        fill.color = if (runLock) Ui.GAS else Color.argb(if (c.pressed) 70 else 30, 255, 255, 255)
        cv.drawCircle(ox, ly, 16 * dp, fill)
        label(cv, "LOCK", ox, ly + 4 * dp, 28 * dp, 9f, if (runLock) Color.BLACK else Ui.TEXT_DIM)
        val kx = ox + moveX * r; val ky = oy - moveY * r
        fill.color = if (active) Ui.ACCENT else Color.argb(150, 200, 210, 225)
        cv.drawCircle(kx, ky, r * 0.42f, fill)
        if (!c.pressed && !runLock) label(cv, "MOVE · push up to lock run", ox, oy + r + 22 * dp, c.rect.width(), 11f, Ui.TEXT_DIM, false)
    }

    private fun drawAimPad(cv: Canvas, c: Ctl) {
        if (c.pressed) return
        label(cv, if (settings.lookStick) "HOLD AND DRAG TO LOOK" else "SWIPE HERE TO LOOK", center.left + center.width() * 0.3f, c.rect.top + 18 * dp, c.rect.width() * 0.6f, 11f, Ui.TEXT_DIM, false)
    }

    private fun drawUtility(cv: Canvas, c: Ctl) {
        val r = c.rect
        val rr = r.height() / 2
        fill.color = if (c.pressed) Ui.TEAL_DARK else if (Ui.amoled) Color.BLACK else Color.argb(210, 24, 28, 36)
        cv.drawRect(r, fill)
        stroke.color = if (c.pressed) Ui.TEAL else Color.argb(36, 255, 255, 255); stroke.strokeWidth = 1.2f * dp
        cv.drawRect(r, stroke)
        label(cv, c.label, r.centerX(), r.centerY() + 4.5f * dp, r.width() - 10 * dp, 12f)
    }

    private fun drawTouchHint(cv: Canvas, c: Ctl) {
        if (c.pressed) return
        val hint = if (plane) "TOUCH STICK · drag here: sideways = roll, up/down = pitch" else "TOUCH WHEEL · grab the rim and turn"
        label(cv, hint, c.rect.centerX(), c.rect.bottom - 4 * dp, c.rect.width(), 12f, Ui.TEXT_DIM, false)
    }

    // ----- car: steering wheel -----
    private val spoke = Path()
    private val arcRect = RectF()

    private fun drawWheel(cv: Canvas) {
        val cx = center.centerX(); val cy = center.centerY(); val r = wheelRadius()
        val rimW = r * 0.17f
        val rr = r - rimW / 2
        val hubR = r * 0.28f
        cv.save()
        cv.rotate(steerDeg().coerceIn(-settings.range, settings.range), cx, cy)
        // spokes: right, left, bottom
        fill.shader = metal
        for (a in floatArrayOf(0f, 180f, 90f)) {
            cv.save(); cv.rotate(a, cx, cy)
            spoke.reset()
            spoke.moveTo(cx + hubR * 0.7f, cy - r * 0.13f)
            spoke.lineTo(cx + rr, cy - r * 0.07f)
            spoke.lineTo(cx + rr, cy + r * 0.07f)
            spoke.lineTo(cx + hubR * 0.7f, cy + r * 0.13f)
            spoke.close()
            cv.drawPath(spoke, fill)
            cv.restore()
        }
        fill.shader = null
        // rim
        arcRect.set(cx - rr, cy - rr, cx + rr, cy + rr)
        stroke.strokeCap = Paint.Cap.BUTT
        stroke.color = Color.rgb(28, 32, 40); stroke.strokeWidth = rimW
        cv.drawCircle(cx, cy, rr, stroke)
        // thicker leather grips at 9 and 3 o'clock
        stroke.color = Color.rgb(16, 18, 22); stroke.strokeWidth = rimW * 1.28f
        cv.drawArc(arcRect, 145f, 70f, false, stroke)
        cv.drawArc(arcRect, -35f, 70f, false, stroke)
        // edge highlights
        stroke.color = Color.argb(140, 150, 165, 185); stroke.strokeWidth = 1.5f * dp
        cv.drawCircle(cx, cy, rr - rimW * 0.45f, stroke)
        cv.drawCircle(cx, cy, rr + rimW * 0.45f, stroke)
        // top-center marker
        stroke.color = Ui.ACCENT; stroke.strokeWidth = rimW * 1.02f
        cv.drawArc(arcRect, 263f, 14f, false, stroke)
        stroke.strokeCap = Paint.Cap.ROUND
        // hub
        fill.shader = hubShader
        cv.drawCircle(cx, cy, hubR, fill)
        fill.shader = null
        stroke.color = Color.argb(160, 90, 120, 160); stroke.strokeWidth = 2 * dp
        cv.drawCircle(cx, cy, hubR, stroke)
        cv.restore()
        // glowing arc outside the rim: how much steering the game is getting, like a speedometer sweep
        val steer = state.steer
        if (kotlin.math.abs(steer) > 0.01f) {
            val ar = r + 10 * dp
            arcRect.set(cx - ar, cy - ar, cx + ar, cy + ar)
            glow.color = if (steer > 0) Ui.ACCENT else Ui.ACCENT_DARK
            glow.alpha = 255; glow.strokeWidth = 5 * dp; glow.strokeCap = Paint.Cap.ROUND
            glow.setShadowLayer(12 * dp, 0f, 0f, glow.color)
            cv.drawArc(arcRect, -90f, steer * 120f, false, glow)
            glow.strokeCap = Paint.Cap.BUTT
        }
        setText(22f, Color.WHITE, true)
        cv.drawText("${(steer * 100).toInt()}%", cx, cy + 8 * dp, text)
    }

    // ----- plane: yoke with an attitude indicator in its hub -----
    private val horizon = Path()
    private val tmp = RectF()

    private fun drawYoke(cv: Canvas) {
        val r = wheelRadius()
        val cx = center.centerX()
        val pitchN = (pitchDeg() / settings.pitchRange).coerceIn(-1f, 1f)
        val cy = center.centerY() - pitchN * center.height() * 0.12f   // pushed forward = yoke moves away (up)
        val roll = steerDeg().coerceIn(-90f, 90f)

        // column coming out of the panel
        fill.shader = column
        cv.drawRect(cx - r * 0.07f, cy, cx + r * 0.07f, center.bottom, fill)
        fill.shader = null

        cv.save()
        cv.rotate(roll, cx, cy)
        val dark = Color.rgb(26, 29, 35)
        val edge = Color.rgb(74, 82, 96)
        stroke.color = edge; stroke.strokeWidth = 1.5f * dp
        fill.color = dark
        // arms
        tmp.set(cx - r, cy - r * 0.08f, cx + r, cy + r * 0.08f)
        cv.drawRoundRect(tmp, r * 0.08f, r * 0.08f, fill); cv.drawRoundRect(tmp, r * 0.08f, r * 0.08f, stroke)
        // grips (ram's horns) with thumb buttons
        for (side in floatArrayOf(-1f, 1f)) {
            val gx = cx + side * (r - r * 0.11f)
            tmp.set(gx - r * 0.11f, cy - r * 0.62f, gx + r * 0.11f, cy + r * 0.34f)
            fill.color = dark
            cv.drawRoundRect(tmp, r * 0.11f, r * 0.11f, fill); cv.drawRoundRect(tmp, r * 0.11f, r * 0.11f, stroke)
            fill.color = if (side < 0) Ui.BRAKE else Ui.ACCENT
            cv.drawCircle(gx, cy - r * 0.5f, r * 0.045f, fill)
        }
        // center block
        tmp.set(cx - r * 0.3f, cy - r * 0.22f, cx + r * 0.3f, cy + r * 0.22f)
        fill.shader = hubShader
        cv.drawRoundRect(tmp, r * 0.08f, r * 0.08f, fill)
        fill.shader = null
        cv.drawRoundRect(tmp, r * 0.08f, r * 0.08f, stroke)
        cv.restore()

        // attitude indicator in the hub, level with the world rather than the yoke
        val ar = r * 0.18f
        cv.save()
        horizon.reset(); horizon.addCircle(cx, cy, ar, Path.Direction.CW)
        cv.clipPath(horizon)
        cv.rotate(-roll, cx, cy)
        val shift = pitchN * ar * 0.8f
        fill.color = Color.rgb(52, 120, 200); cv.drawRect(cx - ar * 2, cy - ar * 2, cx + ar * 2, cy + shift, fill)
        fill.color = Color.rgb(140, 95, 50); cv.drawRect(cx - ar * 2, cy + shift, cx + ar * 2, cy + ar * 2, fill)
        stroke.color = Color.WHITE; stroke.strokeWidth = 1.5f * dp
        cv.drawLine(cx - ar * 2, cy + shift, cx + ar * 2, cy + shift, stroke)
        cv.restore()
        stroke.color = Color.YELLOW; stroke.strokeWidth = 2.5f * dp
        cv.drawLine(cx - ar * 0.6f, cy, cx - ar * 0.2f, cy, stroke)
        cv.drawLine(cx + ar * 0.2f, cy, cx + ar * 0.6f, cy, stroke)
        stroke.color = edge; stroke.strokeWidth = 2 * dp
        cv.drawCircle(cx, cy, ar, stroke)

        setText(14f, Ui.TEXT_DIM, true)
        cv.drawText("ROLL ${(state.steer * 100).toInt()}%    PITCH ${(state.pitch * 100).toInt()}%", cx, center.top + 16 * dp, text)
    }

    // ----- plane: throttle lever -----
    private fun leverTravel(r: RectF) = r.height() - 140 * dp

    private fun drawThrottle(cv: Canvas, c: Ctl) {
        val r = c.rect
        panel(cv, c)
        val slotTop = r.top + 90 * dp
        val slotBottom = slotTop + leverTravel(r)
        val x = r.centerX()
        // ticks every 25%
        stroke.color = Color.argb(90, 255, 255, 255); stroke.strokeWidth = 2 * dp
        for (t in 0..4) {
            val ty = slotBottom - (slotBottom - slotTop) * t / 4f
            cv.drawLine(r.left + 12 * dp, ty, r.left + 24 * dp, ty, stroke)
            cv.drawLine(r.right - 24 * dp, ty, r.right - 12 * dp, ty, stroke)
        }
        // slot, lit below the lever
        fill.color = Color.rgb(12, 14, 19)
        cv.drawRect(x - 6 * dp, slotTop, x + 6 * dp, slotBottom, fill)
        val ky = slotBottom - (slotBottom - slotTop) * c.value
        fill.color = Ui.ACCENT
        cv.drawRect(x - 4 * dp, ky, x + 4 * dp, slotBottom, fill)
        // lever knob
        val kw = r.width() * 0.34f
        tmp.set(x - kw, ky - 22 * dp, x + kw, ky + 22 * dp)
        fill.shader = LinearGradient(0f, tmp.top, 0f, tmp.bottom, Color.rgb(70, 77, 90), Color.rgb(20, 23, 28), Shader.TileMode.CLAMP)
        cv.drawRect(tmp, fill)
        fill.shader = null
        stroke.color = Color.argb(60, 255, 255, 255); stroke.strokeWidth = 2 * dp
        for (g in -1..1) cv.drawLine(tmp.left + 14 * dp, ky + g * 8 * dp, tmp.right - 14 * dp, ky + g * 8 * dp, stroke)
        if (c.pressed) drawGlow(cv, tmp, Ui.ACCENT, 0.8f)

        label(cv, c.label, x, r.top + 28 * dp, r.width() - 16 * dp, 15f)
        setText(22f, Color.WHITE, true)
        cv.drawText("${(c.value * 100).toInt()}%", x, r.top + 60 * dp, text)
        badge(cv, Protocol.RT, r.right - 22 * dp, r.top + 22 * dp, 15 * dp)
        label(cv, "IDLE", x, r.bottom - 14 * dp, r.width(), 11f, Ui.TEXT_DIM, false)
    }

    // ----- plane: rudder -----
    private fun drawRudder(cv: Canvas, c: Ctl) {
        val r = c.rect
        panel(cv, c)
        val knobR = r.height() * 0.24f
        val left = r.left + knobR + 8 * dp
        val right = r.right - knobR - 8 * dp
        val y = r.centerY() + 10 * dp
        stroke.color = Color.rgb(12, 14, 19); stroke.strokeWidth = 8 * dp
        cv.drawLine(left, y, right, y, stroke)
        val kx = r.centerX() + c.value * (right - left) / 2f
        stroke.color = Ui.ACCENT; stroke.strokeWidth = 6 * dp
        if (c.value != 0f) cv.drawLine(r.centerX(), y, kx, y, stroke)
        stroke.color = Color.WHITE; stroke.strokeWidth = 2 * dp
        cv.drawLine(r.centerX(), y - 12 * dp, r.centerX(), y + 12 * dp, stroke)
        fill.shader = LinearGradient(0f, y - knobR, 0f, y + knobR, Color.rgb(70, 77, 90), Color.rgb(20, 23, 28), Shader.TileMode.CLAMP)
        cv.drawCircle(kx, y, knobR, fill)
        fill.shader = null
        if (c.pressed) {
            glow.color = Ui.ACCENT; glow.alpha = 255; glow.strokeWidth = 2 * dp
            glow.setShadowLayer(14 * dp, 0f, 0f, Ui.ACCENT)
            cv.drawCircle(kx, y, knobR, glow)
        }
        label(cv, "L        ${c.label}        R", r.centerX(), r.top + 18 * dp, r.width() - 16 * dp, 12f, Ui.TEXT_DIM)
    }

    companion object {
        private const val COMMIT_NS = 70_000_000L   // how long a released weapon-wheel choice stays on the stick
        private val BADGE_BITS = (0..17).map { 1 shl it }

        /** Finger contact size in pixels; falls back to the normalized size on devices without touchMajor. */
        fun touchSize(e: MotionEvent, i: Int): Float {
            val major = e.getTouchMajor(i)
            return if (major > 0f) major else e.getSize(i) * 1000f
        }
    }
}
