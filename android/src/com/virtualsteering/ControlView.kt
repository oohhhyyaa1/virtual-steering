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
) : View(context) {

    enum class Kind { GAS, BRAKE, THROTTLE, RUDDER, BUTTON, CENTER, SETTINGS, EXIT, WHEEL }

    class Ctl(val kind: Kind, val label: String, val bit: Int = 0) {
        val rect = RectF()
        @Volatile var value = 0f      // pedals / sliders
        @Volatile var pressed = false
        var bg: Shader? = null        // cached gradients, rebuilt on layout
        var fill: Shader? = null
    }

    private val dp = resources.displayMetrics.density
    private val plane get() = state.mode == Protocol.MODE_PLANE
    @Volatile private var controls = listOf<Ctl>()
    private val byPointer = HashMap<Int, Ctl>()
    private val dragStart = HashMap<Int, Pair<Float, Float>>()  // pointer -> (start y, start value) for the throttle lever
    /** Status line, re-read every frame (connection, ping, rumble). */
    var status: () -> String = { "" }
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
        Canvas(b).drawCircle(s / 2f, s / 2f, 0.9f * dp, Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(34, 170, 180, 255) })
        return b
    }

    // ---------- layout ----------
    private fun buildControls(w: Int, h: Int) {
        val list = ArrayList<Ctl>()
        val m = 14 * dp
        val gap = 8 * dp
        val btnH = h * settings.buttonHeight
        val pedalW = w * settings.pedalWidth
        val swap = settings.swapSides

        // Top row: the user's buttons
        val buttons = settings.visibleButtons().map { (def, label) -> Ctl(Kind.BUTTON, label, def.bit) }
        if (buttons.isNotEmpty()) {
            val bw = (w - 2 * m - gap * (buttons.size - 1)) / buttons.size
            buttons.forEachIndexed { i, b -> val l = m + i * (bw + gap); b.rect.set(l, m, l + bw, m + btnH) }
        }
        list += buttons
        val rowBottom = if (buttons.isEmpty()) m else m + btnH

        // Utility row
        val uw = 96 * dp
        val uh = 40 * dp
        val uy = rowBottom + 10 * dp
        val cx = w / 2f
        list += Ctl(Kind.CENTER, "CENTER").apply { rect.set(cx - uw * 1.5f - gap, uy, cx - uw * 0.5f - gap, uy + uh) }
        list += Ctl(Kind.SETTINGS, "SETTINGS").apply { rect.set(cx - uw * 0.5f, uy, cx + uw * 0.5f, uy + uh) }
        list += Ctl(Kind.EXIT, "EXIT").apply { rect.set(cx + uw * 0.5f + gap, uy, cx + uw * 1.5f + gap, uy + uh) }
        statusY = uy + uh / 2f + 5 * dp

        // Side controls
        val sideTop = uy + uh + 12 * dp
        val left = RectF(m, sideTop, m + pedalW, h - m)
        val right = RectF(w - m - pedalW, sideTop, w - m, h - m)
        if (plane) {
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

        for (c in list) {
            val isBtn = c.kind == Kind.BUTTON
            c.bg = LinearGradient(0f, c.rect.top, 0f, c.rect.bottom,
                if (isBtn) Color.rgb(28, 36, 92) else Color.rgb(22, 30, 82),
                if (isBtn) Color.rgb(14, 20, 58) else Color.rgb(9, 13, 42), Shader.TileMode.CLAMP)
            c.fill = when (c.kind) {
                // gauge glow: bright at the level line, fading toward the bottom
                Kind.GAS -> LinearGradient(0f, c.rect.top, 0f, c.rect.bottom,
                    Color.argb(235, 90, 250, 255), Color.argb(70, 20, 190, 160), Shader.TileMode.CLAMP)
                Kind.BRAKE -> LinearGradient(0f, c.rect.top, 0f, c.rect.bottom,
                    Color.argb(235, 255, 120, 225), Color.argb(70, 120, 60, 255), Shader.TileMode.CLAMP)
                else -> LinearGradient(c.rect.left, 0f, c.rect.right, 0f, Ui.ACCENT, Ui.ACCENT_DARK, Shader.TileMode.CLAMP)
            }
        }
        // dusk sky -> deep navy, like a night-drive dashboard
        background = LinearGradient(0f, 0f, 0f, h.toFloat(),
            intArrayOf(Color.rgb(46, 36, 92), Color.rgb(20, 24, 72), Color.rgb(6, 9, 30)), floatArrayOf(0f, 0.45f, 1f), Shader.TileMode.CLAMP)
        val r = wheelRadius()
        centerGlow = RadialGradient(center.centerX(), center.centerY(), r * 1.6f,
            Color.argb(90, 124, 92, 255), Color.argb(0, 124, 92, 255), Shader.TileMode.CLAMP)
        metal = LinearGradient(0f, center.centerY() - r * 0.13f, 0f, center.centerY() + r * 0.13f,
            intArrayOf(Color.rgb(200, 204, 245), Color.rgb(112, 118, 180), Color.rgb(58, 64, 118)), null, Shader.TileMode.CLAMP)
        column = LinearGradient(center.centerX() - r * 0.07f, 0f, center.centerX() + r * 0.07f, 0f,
            intArrayOf(Color.rgb(40, 46, 100), Color.rgb(150, 156, 220), Color.rgb(40, 46, 100)), null, Shader.TileMode.CLAMP)
        hubShader = RadialGradient(center.centerX(), center.centerY() - r * 0.08f, r * 0.32f,
            Color.rgb(52, 62, 130), Color.rgb(10, 14, 44), Shader.TileMode.CLAMP)
        dots = BitmapShader(dotTile(), Shader.TileMode.REPEAT, Shader.TileMode.REPEAT)

        // Touch steering: the whole free center area is the wheel / stick. Added last so other controls win.
        if (settings.touchSteering) list += Ctl(Kind.WHEEL, "").apply { rect.set(center) }
        else { touchSteer = 0f; touchPitch = 0f }

        // Keep the throttle position across relayouts
        controls.firstOrNull { it.kind == Kind.THROTTLE }?.let { old ->
            list.firstOrNull { it.kind == Kind.THROTTLE }?.value = old.value
        }
        controls = list
    }

    private fun wheelRadius() = min(center.width(), center.height()) / 2f * 0.92f

    fun relayout() {
        byPointer.clear()
        dragStart.clear()
        if (width > 0) buildControls(width, height)
        invalidate()
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) = buildControls(w, h)

    // ---------- output (called ~120x/s from the sender thread) ----------
    fun updateState() {
        state.steer = settings.shape(steerDeg() / settings.range)
        var gas = 0f; var brake = 0f; var throttle = 0f; var rudder = 0f; var bits = 0
        for (c in controls) when (c.kind) {
            Kind.GAS -> gas = c.value
            Kind.BRAKE -> brake = c.value
            Kind.THROTTLE -> throttle = c.value
            Kind.RUDDER -> rudder = c.value
            Kind.BUTTON -> if (c.pressed) bits = bits or c.bit
            else -> {}
        }
        if (plane) {
            val p = settings.shape(pitchDeg() / settings.pitchRange)
            state.pitch = if (settings.invertPitch) -p else p
            state.throttle = throttle
            state.rudder = rudder
        } else {
            state.pitch = 0f
            state.throttle = gas
            state.rudder = 0f
        }
        state.brake = brake
        state.buttons = bits
    }

    // ---------- touch ----------
    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(e: MotionEvent): Boolean {
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                val i = e.actionIndex
                val c = hit(e.getX(i), e.getY(i)) ?: return true
                val id = e.getPointerId(i)
                byPointer[id] = c
                c.pressed = true
                if (c.kind == Kind.THROTTLE) dragStart[id] = e.getY(i) to c.value
                if (c.kind == Kind.BUTTON || c.kind == Kind.CENTER) performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP)
                if (c.kind == Kind.CENTER) { tilt.center(); touchSteer = 0f; touchPitch = 0f }
                if (c.kind == Kind.WHEEL) wheelLast[id] = floatArrayOf(e.getX(i), e.getY(i), angleOf(e.getX(i), e.getY(i)))
                track(c, e, i, first = true)
            }
            MotionEvent.ACTION_MOVE -> for (i in 0 until e.pointerCount) {
                byPointer[e.getPointerId(i)]?.let { track(it, e, i, first = false) }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> release(e.getPointerId(e.actionIndex), fire = true)
            MotionEvent.ACTION_CANCEL -> byPointer.keys.toList().forEach { release(it, fire = false) }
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
                c.value = if (first) target else c.value + 0.45f * (target - c.value)  // smooth jitter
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
            Kind.WHEEL -> {
                val g = wheelLast[e.getPointerId(i)] ?: return
                val x = e.getX(i); val y = e.getY(i)
                if (plane) {
                    // virtual stick: drag right = roll right, drag up = push forward (nose down)
                    val travel = wheelRadius() * 0.8f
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

    private fun release(pointerId: Int, fire: Boolean) {
        dragStart.remove(pointerId)
        wheelLast.remove(pointerId)
        val c = byPointer.remove(pointerId) ?: return
        if (byPointer.values.any { it === c }) return  // another finger still on it
        c.pressed = false
        when (c.kind) {
            Kind.GAS, Kind.BRAKE, Kind.RUDDER -> c.value = 0f   // springs back
            Kind.SETTINGS -> if (fire) onSettings()
            Kind.EXIT -> if (fire) onExit()
            else -> {}
        }
    }

    // ---------- drawing ----------
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val stroke = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeCap = Paint.Cap.ROUND }
    private val glow = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE }
    private val text = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.WHITE; textAlign = Paint.Align.CENTER }
    private val bold = Typeface.create(Typeface.DEFAULT, Typeface.BOLD)
    private val rad = 16 * dp

    override fun onDraw(canvas: Canvas) {
        fill.shader = background
        canvas.drawRect(0f, 0f, width.toFloat(), height.toFloat(), fill)
        fill.shader = centerGlow
        canvas.drawCircle(center.centerX(), center.centerY(), wheelRadius() * 1.6f, fill)
        fill.shader = null
        if (!plane) drawRoad(canvas)
        springBack()
        if (plane) drawYoke(canvas) else drawWheel(canvas)
        for (c in controls) when (c.kind) {
            Kind.GAS, Kind.BRAKE -> drawPedal(canvas, c)
            Kind.THROTTLE -> drawThrottle(canvas, c)
            Kind.RUDDER -> drawRudder(canvas, c)
            Kind.BUTTON -> drawButton(canvas, c)
            Kind.WHEEL -> drawTouchHint(canvas, c)
            else -> drawUtility(canvas, c)
        }
        setText(13f, Ui.TEXT_DIM)
        text.textAlign = Paint.Align.RIGHT
        canvas.drawText(status(), width - 16 * dp, statusY, text)
        text.textAlign = Paint.Align.CENTER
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
    private fun panel(cv: Canvas, c: Ctl, corner: Float = rad) {
        fill.shader = c.bg
        cv.drawRoundRect(c.rect, corner, corner, fill)
        fill.shader = dots
        cv.drawRoundRect(c.rect, corner, corner, fill)
        fill.shader = null
        stroke.color = Color.argb(90, 160, 150, 255); stroke.strokeWidth = 1.2f * dp
        cv.drawRoundRect(c.rect, corner, corner, stroke)
    }

    /** Faint road receding toward the horizon behind the wheel. */
    private fun drawRoad(cv: Canvas) {
        val vx = center.centerX(); val vy = center.top + center.height() * 0.18f
        val bottom = height.toFloat()
        val spread = center.width() * 0.55f
        stroke.strokeWidth = 2 * dp
        stroke.color = Color.argb(46, 150, 160, 255)
        cv.drawLine(vx - 6 * dp, vy, vx - spread, bottom, stroke)
        cv.drawLine(vx + 6 * dp, vy, vx + spread, bottom, stroke)
        stroke.color = Color.argb(60, 62, 230, 255)
        var t = 0.08f
        while (t < 1f) {   // dashed centre line, dashes growing as they come closer
            val y1 = vy + (bottom - vy) * t
            val y2 = vy + (bottom - vy) * (t + 0.05f * (0.4f + t))
            cv.drawLine(vx, y1, vx, y2.coerceAtMost(bottom), stroke)
            t += 0.12f * (0.4f + t)
        }
    }

    private fun drawGlow(cv: Canvas, r: RectF, color: Int, amount: Float, corner: Float = rad) {
        if (amount <= 0.01f) return
        glow.color = color
        glow.alpha = (120 + 135 * amount).toInt().coerceAtMost(255)
        glow.strokeWidth = 2 * dp
        glow.setShadowLayer(6 * dp + 18 * dp * amount, 0f, 0f, color)
        cv.drawRoundRect(r, corner, corner, glow)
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
            cv.drawRoundRect(r, rad, rad, fill)
            fill.shader = null
            cv.restore()
            // bright level line with glow
            glow.color = color; glow.alpha = 255; glow.strokeWidth = 3 * dp
            glow.setShadowLayer(10 * dp, 0f, 0f, color)
            val inset = if (top < r.top + rad || top > r.bottom - rad) rad else 4 * dp
            cv.drawLine(r.left + inset, top, r.right - inset, top, glow)
            // edge light on the screen-edge side, like the gauge in a car cluster
            val ex = if (r.centerX() > width / 2f) r.right - 2 * dp else r.left + 2 * dp
            glow.strokeWidth = 3 * dp
            cv.drawLine(ex, max(top, r.top + rad), ex, r.bottom - rad, glow)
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
    }

    private fun drawButton(cv: Canvas, c: Ctl) {
        val r = c.rect
        if (c.pressed) {
            fill.shader = c.fill
            cv.drawRoundRect(r, rad, rad, fill)
            fill.shader = null
            drawGlow(cv, r, Ui.ACCENT, 1f)
        } else panel(cv, c)
        label(cv, c.label, r.centerX(), r.centerY() + 5 * dp, r.width() - 12 * dp, 15f)
    }

    private fun drawUtility(cv: Canvas, c: Ctl) {
        val r = c.rect
        val rr = r.height() / 2
        fill.color = if (c.pressed) Ui.ACCENT_DARK else Color.argb(150, 14, 20, 58)
        cv.drawRoundRect(r, rr, rr, fill)
        stroke.color = if (c.pressed) Ui.ACCENT else Color.argb(120, 160, 150, 255); stroke.strokeWidth = 1.5f * dp
        cv.drawRoundRect(r, rr, rr, stroke)
        label(cv, c.label, r.centerX(), r.centerY() + 4.5f * dp, r.width() - 10 * dp, 12f)
    }

    private fun drawTouchHint(cv: Canvas, c: Ctl) {
        if (c.pressed) return
        val hint = if (plane) "TOUCH STICK · drag here: ◀▶ roll, ▲▼ pitch" else "TOUCH WHEEL · grab the rim and turn"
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
        stroke.color = Color.rgb(26, 32, 80); stroke.strokeWidth = rimW
        cv.drawCircle(cx, cy, rr, stroke)
        // thicker leather grips at 9 and 3 o'clock
        stroke.color = Color.rgb(14, 18, 50); stroke.strokeWidth = rimW * 1.28f
        cv.drawArc(arcRect, 145f, 70f, false, stroke)
        cv.drawArc(arcRect, -35f, 70f, false, stroke)
        // edge highlights
        stroke.color = Color.argb(150, 150, 150, 255); stroke.strokeWidth = 1.5f * dp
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
        stroke.color = Color.argb(160, 160, 150, 255); stroke.strokeWidth = 2 * dp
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
        cv.drawRoundRect(x - 6 * dp, slotTop, x + 6 * dp, slotBottom, 6 * dp, 6 * dp, fill)
        val ky = slotBottom - (slotBottom - slotTop) * c.value
        fill.color = Ui.ACCENT
        cv.drawRoundRect(x - 4 * dp, ky, x + 4 * dp, slotBottom, 4 * dp, 4 * dp, fill)
        // lever knob
        val kw = r.width() * 0.34f
        tmp.set(x - kw, ky - 22 * dp, x + kw, ky + 22 * dp)
        fill.shader = LinearGradient(0f, tmp.top, 0f, tmp.bottom, Color.rgb(70, 77, 90), Color.rgb(20, 23, 28), Shader.TileMode.CLAMP)
        cv.drawRoundRect(tmp, 12 * dp, 12 * dp, fill)
        fill.shader = null
        stroke.color = Color.argb(60, 255, 255, 255); stroke.strokeWidth = 2 * dp
        for (g in -1..1) cv.drawLine(tmp.left + 14 * dp, ky + g * 8 * dp, tmp.right - 14 * dp, ky + g * 8 * dp, stroke)
        if (c.pressed) drawGlow(cv, tmp, Ui.ACCENT, 0.8f, 12 * dp)

        label(cv, c.label, x, r.top + 28 * dp, r.width() - 16 * dp, 15f)
        setText(22f, Color.WHITE, true)
        cv.drawText("${(c.value * 100).toInt()}%", x, r.top + 60 * dp, text)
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
        label(cv, "◀ L        ${c.label}        R ▶", r.centerX(), r.top + 18 * dp, r.width() - 16 * dp, 12f, Ui.TEXT_DIM)
    }

    companion object {
        /** Finger contact size in pixels; falls back to the normalized size on devices without touchMajor. */
        fun touchSize(e: MotionEvent, i: Int): Float {
            val major = e.getTouchMajor(i)
            return if (major > 0f) major else e.getSize(i) * 1000f
        }
    }
}
