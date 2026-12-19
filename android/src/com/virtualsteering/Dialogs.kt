package com.virtualsteering

import android.annotation.SuppressLint
import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.os.Handler
import android.os.Looper
import android.widget.Toast
import android.text.Editable
import android.text.TextWatcher
import android.view.MotionEvent
import android.view.View
import android.widget.Button
import android.widget.CheckBox
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.SeekBar
import android.widget.TextView
import kotlin.math.max
import kotlin.math.roundToInt

object Dialogs {
    /** Set by the activity: opens the drag-and-drop editor on the drive screen. */
    var onEditLayout: (() -> Unit)? = null
    /** Set by the activity: opens the Presets menu. */
    var onOpenPresets: (() -> Unit)? = null
    private var settingsDialog: AlertDialog? = null

    fun settings(a: Activity, s: Settings, tilt: Tilt, onClose: () -> Unit) {
        if (s.mode == Protocol.MODE_SHOOTER) { shooterSettings(a, s, onClose); return }
        val plane = s.mode == Protocol.MODE_PLANE
        val col = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(48, 24, 48, 24) }
        fun slider(label: String, min: Int, max: Int, value: Int, unit: String, set: (Int) -> Unit) =
            addSlider(a, col, label, min, max, value, unit, set)

        var dialog: AlertDialog? = null
        var reopen = false
        col.addView(Button(a).apply {
            text = "Presets: game setups and my presets"
            setOnClickListener { dialog?.dismiss(); onOpenPresets?.invoke() }
        })
        col.addView(Button(a).apply {
            text = "Customize layout (buttons, sides, sizes)"
            setOnClickListener { customizeLayout(a, s, onClose) }
        })
        addPairButton(a, col, s)
        addVoiceButton(a, col, s)
        addHapticButton(a, col, s)
        addHeadButton(a, col, s)
        // ----- Steering Lab -----
        col.addView(TextView(a).apply { text = "STEERING LAB"; textSize = 13f; alpha = 0.7f; letterSpacing = 0.15f; setPadding(0, 24, 0, 4) })
        if (!s.touchSteering) {
            val d = a.resources.displayMetrics.density
            col.addView(LabView(a, s, tilt), LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, (d * 235).toInt()))
            col.addView(ResponseCurveView(a, s, tilt), LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, (d * 110).toInt()))
            col.addView(Button(a).apply {
                text = if (s.calibAt == 0L) "Guided calibration (centre, range, dead zone)" else "Recalibrate steering"
                setOnClickListener { dialog?.dismiss(); calibrateSteering(a, s, tilt, plane) { settings(a, s, tilt, onClose) } }
            })
        }
        col.addView(TextView(a).apply { text = "Steering feel"; textSize = 15f; setPadding(0, 12, 0, 0) })
        col.addView(LinearLayout(a).apply {
            orientation = LinearLayout.HORIZONTAL
            listOf("Precise", "Balanced", "Arcade").forEachIndexed { i, n ->
                addView(Button(a).apply {
                    text = n
                    setOnClickListener { s.applyPreset(i); tilt.smoothing = s.smoothing; reopen = true; dialog?.dismiss() }
                }, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f))
            }
        })
        col.addView(TextView(a).apply { text = "Response curve"; textSize = 15f; setPadding(0, 12, 0, 0) })
        val curveBox = android.widget.RadioGroup(a).apply { orientation = LinearLayout.HORIZONTAL }
        listOf("Soft center", "Linear", "Aggressive").forEachIndexed { i, n ->
            curveBox.addView(android.widget.RadioButton(a).apply { text = n; id = 100 + i; isChecked = s.curveType == i })
        }
        col.addView(curveBox)
        if (!s.touchSteering) col.addView(CheckBox(a).apply {
            text = "Drift compensation (re-centers slowly only while you hold the wheel still near center)"
            isChecked = s.driftComp
            setOnCheckedChangeListener { _, c -> s.driftComp = c; tilt.driftComp = c }
        })
        col.addView(CheckBox(a).apply {
            text = if (plane) "Touch stick: steer with your finger instead of tilting (no gyro)"
                   else "Touch wheel: steer with your finger instead of tilting (no gyro)"
            isChecked = s.touchSteering
            setOnCheckedChangeListener { _, c -> s.touchSteering = c }
        })
        if (!plane) col.addView(CheckBox(a).apply {
            text = "Touch wheel returns to center when you let go"
            isChecked = s.wheelSelfCenter
            setOnCheckedChangeListener { _, c -> s.wheelSelfCenter = c }
        })
        if (plane) {
            slider("Bank for full roll", 15, 90, s.range.roundToInt(), "°") { s.range = it.toFloat() }
            slider("Tilt for full pitch", 10, 60, s.pitchRange.roundToInt(), "°") { s.pitchRange = it.toFloat() }
        } else {
            // Touch wheel can spin up to 540° each way (1080° lock-to-lock); a tilted phone can't go past 180°.
            if (s.touchSteering)
                slider("Touch wheel turn for full steer, each way", 90, 540, s.range.roundToInt(), "°") { s.range = it.toFloat() }
            else
                slider("Phone tilt for full steer, each way", 30, 180, s.range.roundToInt().coerceAtMost(180), "°") { s.range = it.toFloat() }
        }
        val curve = CurveView(a, s)
        curveBox.setOnCheckedChangeListener { _, id -> s.curveType = id - 100; curve.invalidate() }
        slider("Dead zone", 0, 20, (s.deadzone * 100).roundToInt(), "%") { s.deadzone = it / 100f; curve.invalidate() }
        slider(if (s.curveType == 2) "Aggressiveness" else "Soft center (expo)", 0, 100, (s.expo * 100).roundToInt(), "%") { s.expo = it / 100f; curve.invalidate() }
        col.addView(TextView(a).apply { text = "Steering feel: how far you turn → how much the game steers"; textSize = 13f; alpha = 0.7f; setPadding(0, 16, 0, 4) })
        col.addView(curve, LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, (a.resources.displayMetrics.density * 150).toInt()))
        if (!s.touchSteering)
            slider("Tilt smoothing (higher = steadier, fast moves stay instant)", 0, 100, (s.smoothing * 100).roundToInt(), "%") { s.smoothing = it / 100f }

        col.addView(CheckBox(a).apply {
            text = "Rumble: vibrate when the game shakes the controller"
            isChecked = s.rumbleOn
            setOnCheckedChangeListener { _, c -> s.rumbleOn = c }
        })
        slider("Rumble strength", 20, 150, (s.rumbleStrength * 100).roundToInt(), "%") { s.rumbleStrength = it / 100f }
        if (plane) col.addView(CheckBox(a).apply {
            text = "Invert pitch"; isChecked = s.invertPitch
            setOnCheckedChangeListener { _, c -> s.invertPitch = c }
        })
        if (plane) {
            col.addView(CheckBox(a).apply {
                text = "Invert roll (bank)"; isChecked = s.invertRoll
                setOnCheckedChangeListener { _, c -> s.invertRoll = c }
            })
            col.addView(TextView(a).apply { text = "FLIGHT AXES"; textSize = 13f; alpha = 0.7f; letterSpacing = 0.15f; setPadding(0, 24, 0, 4) })
            slider("Pitch dead zone (0 = use the roll dead zone)", 0, 30, (max(0f, s.pitchDeadzone) * 100).roundToInt(), "%") { s.pitchDeadzone = if (it == 0) -1f else it / 100f }
            slider("Rudder sensitivity", 30, 200, (s.rudderSens * 100).roundToInt(), "%") { s.rudderSens = it / 100f }
            slider("Rudder dead zone", 0, 30, (s.rudderDeadzone * 100).roundToInt(), "%") { s.rudderDeadzone = it / 100f }
            slider("Throttle response (100 = linear, higher = finer at low power)", 50, 250, (s.throttleCurve * 100).roundToInt(), "") { s.throttleCurve = it / 100f }
        }
        col.addView(TextView(a).apply { text = "PEDALS"; textSize = 13f; alpha = 0.7f; letterSpacing = 0.15f; setPadding(0, 24, 0, 4) })
        val gasName = if (plane) "Brakes" else "Gas"
        if (!plane) {
            slider("Gas dead zone", 0, 20, (s.gasDeadzone * 100).roundToInt(), "%") { s.gasDeadzone = it / 100f }
            slider("Gas response (100 = linear, higher = finer start)", 50, 250, (s.gasCurve * 100).roundToInt(), "") { s.gasCurve = it / 100f }
        }
        slider("${if (plane) gasName else "Brake"} dead zone", 0, 20, (s.brakeDeadzone * 100).roundToInt(), "%") { s.brakeDeadzone = it / 100f }
        slider("${if (plane) gasName else "Brake"} response (100 = linear)", 50, 250, (s.brakeCurve * 100).roundToInt(), "") { s.brakeCurve = it / 100f }
        if (!plane) slider("Speed-sensitive steering (less steering at speed; needs game telemetry)", 0, 60,
            (s.speedSteer * 100).roundToInt(), "%") { s.speedSteer = it / 100f }
        displaySettings(a, col, s)
        col.addView(CheckBox(a).apply {
            text = "Cockpit mode: dim the utility buttons and hide the status line while driving"
            isChecked = s.cockpitMode
            setOnCheckedChangeListener { _, c -> s.cockpitMode = c }
        })
        col.addView(CheckBox(a).apply {
            text = "Pressure-sensitive pedals (press harder = more). Off = slide up for more."
            isChecked = s.pedalPressure
            setOnCheckedChangeListener { _, c -> s.pedalPressure = c }
        })
        col.addView(Button(a).apply {
            text = if (s.pressureCalibrated) "Recalibrate pressure" else "Calibrate pressure"
            setOnClickListener { calibratePressure(a, s) {} }
        })

        dialog = AlertDialog.Builder(a)
            .setTitle(if (plane) "Plane settings" else "Car settings")
            .setView(ScrollView(a).apply { addView(col) })
            .setPositiveButton("Done", null)
            .setOnDismissListener { settingsDialog = null; if (reopen) settings(a, s, tilt, onClose) else onClose() }
            .show()
        settingsDialog = dialog
    }

    /** Live view of the tilt pipeline: the phone as you hold it, the steering that comes out, raw angles and drift. */
    @SuppressLint("ViewConstructor")
    private class LabView(context: Context, private val s: Settings, private val tilt: Tilt) : View(context) {
        private val p = Paint(Paint.ANTI_ALIAS_FLAG)
        private val dp = context.resources.displayMetrics.density
        private val r = android.graphics.RectF()
        override fun onDraw(c: Canvas) {
            val w = width.toFloat(); val h = height.toFloat()
            // phone outline rotated by the wheel angle
            val ph = minOf(h, w * 0.32f)
            val cx = ph * 0.55f; val cy = h / 2
            c.save(); c.rotate(tilt.wheelDeg, cx, cy)
            p.style = Paint.Style.STROKE; p.strokeWidth = 3 * dp; p.color = Ui.ACCENT
            r.set(cx - ph * 0.45f, cy - ph * 0.22f, cx + ph * 0.45f, cy + ph * 0.22f)
            c.drawRoundRect(r, 8 * dp, 8 * dp, p)
            p.style = Paint.Style.FILL; c.drawCircle(cx + ph * 0.38f, cy, 3 * dp, p)
            c.restore()
            p.color = Color.argb(90, 255, 255, 255); p.strokeWidth = 1.5f * dp
            c.drawLine(cx, cy - ph * 0.4f, cx, cy + ph * 0.4f, p)
            // output bar + readings, shrunk to fit the dialog
            val out = s.shape(tilt.wheelDeg / s.range)
            val bx = ph * 1.15f; val bw = w - bx - 8 * dp; val by = h * 0.12f
            p.color = Color.argb(60, 255, 255, 255)
            r.set(bx, by, bx + bw, by + 12 * dp); c.drawRect(r, p)
            p.color = Ui.ACCENT
            val mid = bx + bw / 2
            r.set(minOf(mid, mid + out * bw / 2), by, maxOf(mid, mid + out * bw / 2), by + 12 * dp); c.drawRect(r, p)
            val lines = listOf(
                "Output ${(out * 100).roundToInt()}%",
                "Raw ${"%.1f".format(tilt.rawCenteredWheel)}° → filtered ${"%.1f".format(tilt.wheelDeg)}°  ·  pitch ${"%.1f".format(tilt.pitchDeg)}°",
                "Turning ${tilt.rateDps.roundToInt()}°/s  ·  drift corrected ${"%.2f".format(tilt.driftOffset)}° (${if (tilt.driftComp) "on" else "off"})",
                Perf.sender?.stats()?.takeIf { it.hz > 0 }?.let { "Sender ${it.hz.roundToInt()} Hz · gap 99% ${"%.1f".format(it.periodP99Ms)} ms (max ${"%.0f".format(it.periodMaxMs)})" } ?: "Sender idle",
                if (s.calibAt == 0L) "Not calibrated yet" else "Calibrated: hand shake ${"%.1f".format(s.calibJitter)}°, " +
                    java.text.DateFormat.getDateInstance(java.text.DateFormat.SHORT).format(java.util.Date(s.calibAt)),
                if (tilt.updatesPerSec > 0) "${tilt.sensorName} · ${tilt.updatesPerSec} Hz" else "Sensor idle",
                "CENTER on the drive screen recenters")
            var y = by + 34 * dp
            for ((i, line) in lines.withIndex()) {
                p.color = if (i == 0) Color.WHITE else Color.argb(185, 255, 255, 255)
                p.textSize = (if (i == 0) 14 else 12) * dp
                while (p.measureText(line) > bw && p.textSize > 8 * dp) p.textSize -= 0.5f * dp
                c.drawText(line, bx, y, p)
                y += 21 * dp
            }
            postInvalidateOnAnimation()
        }
    }

    /** The response curve as it is now: dead zone shaded, the live wheel position as a dot. Pass explicit values to preview a result. */
    @SuppressLint("ViewConstructor")
    private class ResponseCurveView(context: Context, private val s: Settings, private val tilt: Tilt?,
                            private val dz: Float? = null, private val range: Float? = null) : View(context) {
        private val p = Paint(Paint.ANTI_ALIAS_FLAG)
        private val dp = context.resources.displayMetrics.density
        override fun onDraw(c: Canvas) {
            val w = width.toFloat(); val h = height.toFloat(); val pad = 10 * dp
            val x0 = pad; val x1 = w - pad; val y0 = h - pad; val y1 = pad
            val dead = dz ?: s.deadzone; val rng = range ?: s.range
            p.style = Paint.Style.FILL; p.color = Color.argb(40, 255, 255, 255)
            c.drawRect(x0 + (x1 - x0) * (0.5f - dead / 2), y1, x0 + (x1 - x0) * (0.5f + dead / 2), y0, p)   // dead zone
            p.style = Paint.Style.STROKE; p.strokeWidth = 1 * dp; p.color = Color.argb(90, 255, 255, 255)
            c.drawLine(x0, (y0 + y1) / 2, x1, (y0 + y1) / 2, p); c.drawLine((x0 + x1) / 2, y0, (x0 + x1) / 2, y1, p)
            p.strokeWidth = 2.5f * dp; p.color = Ui.ACCENT
            val path = android.graphics.Path()
            for (i in 0..100) {
                val x = -1f + i / 50f
                val y = FlightMath.shape(x, dead, s.expo, s.curveType)
                val px = x0 + (x + 1) / 2 * (x1 - x0); val py = y0 - (y + 1) / 2 * (y0 - y1)
                if (i == 0) path.moveTo(px, py) else path.lineTo(px, py)
            }
            c.drawPath(path, p)
            if (tilt != null) {   // where the wheel is right now
                val x = (tilt.wheelDeg / rng).coerceIn(-1f, 1f)
                val y = FlightMath.shape(x, dead, s.expo, s.curveType)
                p.style = Paint.Style.FILL; p.color = Color.WHITE
                c.drawCircle(x0 + (x + 1) / 2 * (x1 - x0), y0 - (y + 1) / 2 * (y0 - y1), 4 * dp, p)
                postInvalidateOnAnimation()
            }
        }
    }

    /**
     * Guided calibration: hold still (measures shake), turn fully left, fully right (plane: pitch too), then apply the
     * suggested range and dead zone. The steps live in [Calibration] so they can be tested without a phone.
     */
    private fun calibrateSteering(a: Activity, s: Settings, tilt: Tilt, plane: Boolean, onDone: () -> Unit) {
        val cal = Calibration(plane)
        val col = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(48, 24, 48, 0) }
        val text = TextView(a).apply { textSize = 15f }
        val live = TextView(a).apply { textSize = 13f; alpha = 0.8f; setPadding(0, 12, 0, 0) }
        val preview = FrameLayoutHolder(a)
        col.addView(text); col.addView(live); col.addView(preview)
        var started = false
        val handler = android.os.Handler(android.os.Looper.getMainLooper())
        lateinit var dialog: AlertDialog
        fun refresh() {
            val next = dialog.getButton(AlertDialog.BUTTON_POSITIVE)
            when (cal.step) {
                Calibration.Step.CENTER -> if (!started) { text.text = "Hold the phone the way you drive, as still as you can, then tap Start."; next.text = "Start"; next.isEnabled = true }
                    else { text.text = "Keep still…"; live.text = "${cal.samples} readings"; next.text = "Next"; next.isEnabled = cal.samples >= Calibration.MIN_STILL }
                Calibration.Step.LEFT -> { text.text = "Turn the phone LEFT as far as is comfortable, then tap Next."; live.text = "Reached ${cal.reached.roundToInt()}°"; next.isEnabled = cal.reached >= Calibration.MIN_TURN }
                Calibration.Step.RIGHT -> { text.text = "Now turn it RIGHT as far as is comfortable, then tap Next."; live.text = "Reached ${cal.reached.roundToInt()}°"; next.isEnabled = cal.reached >= Calibration.MIN_TURN }
                Calibration.Step.FORWARD -> { text.text = "Tilt the top edge AWAY from you (push forward), then tap Next."; live.text = "Reached ${cal.reached.roundToInt()}°"; next.isEnabled = cal.reached >= Calibration.MIN_TURN }
                Calibration.Step.BACK -> { text.text = "Tilt the top edge TOWARD you (pull back), then tap Next."; live.text = "Reached ${cal.reached.roundToInt()}°"; next.isEnabled = cal.reached >= Calibration.MIN_TURN }
                Calibration.Step.DONE -> {
                    val r = cal.result()
                    text.text = "Full turn ${r.range.roundToInt()}°" + (r.pitchRange?.let { ", full pitch ${it.roundToInt()}°" } ?: "") +
                        ", dead zone ${(r.deadzone * 100).roundToInt()}% (your hand shakes about ${"%.1f".format(r.jitterDeg)}°). Tap Apply to use it."
                    live.text = ""; next.text = "Apply"; next.isEnabled = true
                    preview.removeAllViews(); preview.addView(ResponseCurveView(a, s, null, r.deadzone, r.range), android.view.ViewGroup.LayoutParams(-1, (a.resources.displayMetrics.density * 110).toInt()))
                }
            }
        }
        val tick = object : Runnable {
            override fun run() {
                if (!dialog.isShowing) return
                if (started || cal.step != Calibration.Step.CENTER) cal.feed(tilt.rawCenteredWheel, tilt.rawCenteredPitch)
                refresh()
                handler.postDelayed(this, 20)
            }
        }
        dialog = AlertDialog.Builder(a).setTitle("Calibrate steering").setView(col)
            .setPositiveButton("Start", null).setNegativeButton("Cancel") { _, _ -> onDone() }
            .setOnCancelListener { onDone() }.create()
        dialog.setOnShowListener {
            dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener {
                if (cal.step == Calibration.Step.CENTER && !started) { tilt.center(); started = true }
                else if (cal.step == Calibration.Step.DONE) {
                    val r = cal.result()
                    s.range = r.range; s.deadzone = r.deadzone
                    r.pitchRange?.let { s.pitchRange = it }
                    s.calibJitter = r.jitterDeg; s.calibAt = System.currentTimeMillis()
                    dialog.dismiss(); onDone()
                } else cal.next()
            }
            handler.post(tick)
        }
        dialog.show()
    }

    private class FrameLayoutHolder(context: Context) : android.widget.FrameLayout(context)

    private fun addSlider(a: Activity, col: LinearLayout, label: String, min: Int, max: Int, value: Int, unit: String, set: (Int) -> Unit) {
        val t = TextView(a).apply { textSize = 15f; setPadding(0, 16, 0, 0) }
        fun show(v: Int) { t.text = "$label: $v$unit" }
        show(value)
        col.addView(t)
        col.addView(SeekBar(a).apply {
            this.max = max - min
            progress = value - min
            setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(sb: SeekBar, p: Int, fromUser: Boolean) { show(p + min); if (fromUser) set(p + min) }
                override fun onStartTrackingTouch(sb: SeekBar) {}
                override fun onStopTrackingTouch(sb: SeekBar) {}
            })
        })
    }

    /** Shooter mode: aim feel, AIM button behavior, extra FIRE button. */
    private fun addVoiceButton(a: Activity, col: LinearLayout, s: Settings) {
        col.addView(Button(a).apply {
            text = "Voice race engineer: spoken lap times and warnings"
            setOnClickListener { voiceDialog(a, s) }
        })
    }

    /** Switches and limits for the spoken announcements of this game profile. Applies the next time the controller screen opens. */
    private fun voiceDialog(a: Activity, s: Settings) {
        val store = s.voice(); val c = store.load()
        val col = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(40, 20, 40, 20) }
        fun check(label: String, get: () -> Boolean, set: (Boolean) -> Unit) = col.addView(CheckBox(a).apply { text = label; isChecked = get(); setOnCheckedChangeListener { _, v -> set(v) } })
        fun slider(label: String, min: Int, max: Int, get: () -> Int, set: (Int) -> Unit, unit: String) {
            val t = TextView(a); fun show(v: Int) { t.text = "$label: $v$unit" }; show(get()); col.addView(t)
            col.addView(SeekBar(a).apply { this.max = max - min; progress = get() - min
                setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                    override fun onProgressChanged(sb: SeekBar, p: Int, fromUser: Boolean) { show(p + min); if (fromUser) set(p + min) }
                    override fun onStartTrackingTouch(sb: SeekBar) {}
                    override fun onStopTrackingTouch(sb: SeekBar) {}
                }) })
        }
        col.addView(TextView(a).apply { text = "Speaks with this phone's own text-to-speech; nothing is sent anywhere. It stays silent while the game is paused, in a menu or in a replay, and only speaks values the game really reports." })
        check("Speak announcements", { c.enabled }, { c.enabled = it })
        check("Lap times", { c.laps }, { c.laps = it }); check("Personal best", { c.bestLap }, { c.bestLap = it }); check("Slower than your best lap", { c.slowerLap }, { c.slowerLap = it })
        check("Low fuel", { c.fuel }, { c.fuel = it }); check("Engine temperature", { c.engineTemp }, { c.engineTemp = it })
        check("Position changes", { c.position }, { c.position = it }); check("Pit limiter", { c.pit }, { c.pit = it }); check("High G (flight simulators)", { c.flight }, { c.flight = it })
        slider("Warn below fuel", 3, 50, { c.lowFuelPct }, { c.lowFuelPct = it }, " %")
        slider("Warn above engine temperature", 60, 200, { c.tempLimitC }, { c.tempLimitC = it }, " C")
        slider("Warn above G-force", 2, 12, { c.gLimit.toInt() }, { c.gLimit = it.toFloat() }, " G")
        slider("Do not repeat a warning for", 5, 300, { c.cooldownSec }, { c.cooldownSec = it }, " s")
        slider("Speech speed", 50, 200, { (c.rate * 100).toInt() }, { c.rate = it / 100f }, " %")
        slider("Volume", 0, 100, { (c.volume * 100).toInt() }, { c.volume = it / 100f }, " %")
        col.addView(Button(a).apply { text = "Test the voice"; setOnClickListener {
            val sp = Speaker(a); sp.configure(c.rate, c.volume)
            Handler(Looper.getMainLooper()).postDelayed({ if (sp.ready) sp.test() else Toast.makeText(a, sp.state, Toast.LENGTH_LONG).show(); Handler(Looper.getMainLooper()).postDelayed({ sp.shutdown() }, 4000) }, 1200)
        } })
        AlertDialog.Builder(a).setTitle("Voice race engineer").setView(ScrollView(a).apply { addView(col) })
            .setPositiveButton("Save") { _, _ -> store.save(c) }.setNegativeButton("Cancel", null).show()
    }

    private fun addHapticButton(a: Activity, col: LinearLayout, s: Settings) {
        col.addView(Button(a).apply {
            text = "Vibration patterns: design your own"
            setOnClickListener { HapticDialogs.assign(a, s) }
        })
    }

    private fun addHeadButton(a: Activity, col: LinearLayout, s: Settings) {
        col.addView(Button(a).apply {
            text = "Head tracking for OpenTrack"
            setOnClickListener { headDialog(a, s) }
        })
    }

    /** Orientation of the phone sent to OpenTrack through the PC app. It only measures turning (yaw, pitch, roll), never position. */
    private fun headDialog(a: Activity, s: Settings) {
        val store = s.head(); val c = store.load()
        val col = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(40, 20, 40, 20) }
        fun check(label: String, get: () -> Boolean, set: (Boolean) -> Unit) = col.addView(CheckBox(a).apply { text = label; isChecked = get(); setOnCheckedChangeListener { _, v -> set(v) } })
        fun slider(label: String, min: Int, max: Int, get: () -> Int, set: (Int) -> Unit, unit: String) {
            val t = TextView(a); fun show(v: Int) { t.text = "$label: $v$unit" }; show(get()); col.addView(t)
            col.addView(SeekBar(a).apply { this.max = max - min; progress = get() - min
                setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                    override fun onProgressChanged(sb: SeekBar, p: Int, fromUser: Boolean) { show(p + min); if (fromUser) set(p + min) }
                    override fun onStartTrackingTouch(sb: SeekBar) {}
                    override fun onStopTrackingTouch(sb: SeekBar) {}
                }) })
        }
        col.addView(TextView(a).apply { text = "Mount the phone on your head or headset: a phone lying on a desk cannot follow your head. The PC app must have Settings > Head tracking switched on and OpenTrack set to Input: UDP over network. Only rotation is measured; there is no position. Press volume-down while driving to set \"straight ahead\"." })
        check("Send head tracking", { c.enabled }, { c.enabled = it })
        check("Screen faces the way I look (phone on the front of a cap or visor). Off: the screen faces me", { c.mount == HeadPoseMath.MOUNT_FACING_WORLD }, { c.mount = if (it) HeadPoseMath.MOUNT_FACING_WORLD else HeadPoseMath.MOUNT_FACING_USER })
        slider("Yaw sensitivity", 20, 400, { (c.gainYaw * 100).roundToInt() }, { c.gainYaw = it / 100f }, " %")
        slider("Pitch sensitivity", 20, 400, { (c.gainPitch * 100).roundToInt() }, { c.gainPitch = it / 100f }, " %")
        slider("Roll sensitivity", 20, 400, { (c.gainRoll * 100).roundToInt() }, { c.gainRoll = it / 100f }, " %")
        slider("Dead zone (turns smaller than this are ignored)", 0, 50, { (c.deadZoneDeg * 10).roundToInt() }, { c.deadZoneDeg = it / 10f }, " x0.1 degrees")
        slider("Smoothing", 0, 500, { c.smoothingMs }, { c.smoothingMs = it }, " ms")
        check("Invert yaw", { c.invertYaw }, { c.invertYaw = it }); check("Invert pitch", { c.invertPitch }, { c.invertPitch = it }); check("Invert roll", { c.invertRoll }, { c.invertRoll = it })
        col.addView(TextView(a).apply { text = "The direction of each axis (a positive yaw is a turn to the left, positive pitch is up) has not been checked against OpenTrack and your game: if a direction is wrong, invert it here or in OpenTrack."; alpha = 0.8f })
        col.addView(Button(a).apply { text = "Straight ahead now"; setOnClickListener {
            val t = HeadTracker.active; if (t != null) t.recenter() else Toast.makeText(a, "Head tracking runs while the controller screen is open", Toast.LENGTH_LONG).show() } })
        AlertDialog.Builder(a).setTitle("Head tracking").setView(ScrollView(a).apply { addView(col) })
            .setPositiveButton("Save") { _, _ -> store.save(c); Toast.makeText(a, "Applies the next time the controller screen opens", Toast.LENGTH_SHORT).show() }.setNegativeButton("Cancel", null).show()
    }

    private fun addPairButton(a: Activity, col: LinearLayout, s: Settings) {
        col.addView(Button(a).apply {
            text = if (!s.isPaired) "Pair with PC (secure Wi-Fi)" else "Paired with a PC: change or forget"
            setOnClickListener { pairDialog(a, s) }
        })
    }

    /** Type the code shown in Studio > Settings > Phone pairing. Takes effect on the next connection. */
    private fun pairDialog(a: Activity, s: Settings) {
        val col = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(48, 24, 48, 0) }
        col.addView(TextView(a).apply {
            text = "On the PC open Studio > Settings > Phone pairing > Pair a new phone, then type the 6 digits here and connect to the PC over Wi-Fi. " +
                "Your phone then signs its Wi-Fi input, so nobody else on the network can drive your PC."
            textSize = 13f
        })
        val input = EditText(a).apply { hint = "6-digit code"; setSingleLine(); setText(""); inputType = android.text.InputType.TYPE_CLASS_NUMBER }
        col.addView(input)
        val status = TextView(a).apply {
            textSize = 13f; alpha = 0.8f; setPadding(0, 12, 0, 0)
            text = if (!s.isPaired) "Not paired." else (Pairing.status.ifEmpty { if (s.pairShortCode.isNotEmpty()) "Code saved. Connect to the PC over Wi-Fi to finish pairing." else "Paired. Connect to the PC to use it." })
        }
        col.addView(status)
        AlertDialog.Builder(a).setTitle("Pair with PC").setView(col)
            .setPositiveButton("Save code") { _, _ ->
                val text = input.text.toString()
                val short = Pairing.shortCode(text)
                if (short != null) {   // new pairing: forget the old key, the next connection fetches the PC's salt and derives the new one
                    s.forgetPairing(); s.pairShortCode = short
                    android.widget.Toast.makeText(a, "Saved. Connect to the PC over Wi-Fi to finish pairing.", android.widget.Toast.LENGTH_LONG).show()
                } else if (Pairing.parse(text) != null) {   // the 32-letter code of an older PC
                    s.forgetPairing(); s.pairCode = text.uppercase().filter { it != ' ' && it != '-' }
                    android.widget.Toast.makeText(a, "Saved. Reconnect to use it.", android.widget.Toast.LENGTH_LONG).show()
                } else android.widget.Toast.makeText(a, "That code is not valid. Type the 6 digits shown on the PC.", android.widget.Toast.LENGTH_LONG).show()
            }
            .setNeutralButton("Forget") { _, _ -> s.forgetPairing(); Pairing.status = "" }
            .setNegativeButton("Cancel", null).show()
    }

    private fun shooterSettings(a: Activity, s: Settings, onClose: () -> Unit) {
        val col = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(48, 24, 48, 24) }
        fun slider(label: String, min: Int, max: Int, value: Int, unit: String, set: (Int) -> Unit) = addSlider(a, col, label, min, max, value, unit, set)
        var dialog: AlertDialog? = null
        col.addView(Button(a).apply { text = "Presets: GTA 5, Red Dead 2, Call of Duty and more"; setOnClickListener { dialog?.dismiss(); onOpenPresets?.invoke() } })
        col.addView(Button(a).apply { text = "Customize layout (buttons, names, positions)"; setOnClickListener { customizeLayout(a, s, onClose) } })
        addPairButton(a, col, s)
        addVoiceButton(a, col, s)
        addHapticButton(a, col, s)
        addHeadButton(a, col, s)
        col.addView(TextView(a).apply { text = "AIM"; textSize = 13f; alpha = 0.7f; letterSpacing = 0.15f; setPadding(0, 24, 0, 4) })
        col.addView(TextView(a).apply { text = "Swipe the right side of the screen (or drag the FIRE button) to look around. Faster swipe = faster turn."; textSize = 13f; alpha = 0.7f })
        slider("Aim speed (how far the camera turns for a swipe)", 30, 400, (s.aimSens * 100).roundToInt(), "%") { s.aimSens = it / 100f }
        slider("Vertical aim speed, compared to horizontal (lower = calmer up/down)", 30, 200, (s.aimSensY * 100).roundToInt(), "%") { s.aimSensY = it / 100f }
        slider("Aim speed while AIM is on, compared to the above", 30, 200, (s.adsSens * 100).roundToInt(), "%") { s.adsSens = it / 100f }
        col.addView(CheckBox(a).apply { text = "Look like a stick: hold your finger to one side to keep turning (off = swipe)"; isChecked = s.lookStick; setOnCheckedChangeListener { _, c -> s.lookStick = c } })
        col.addView(TextView(a).apply { text = "The game decides how fast a full stick turns. If it is still slow, raise the controller look sensitivity in the game too."; textSize = 12f; alpha = 0.7f })
        slider("Aim boost (raise if slow swipes don't move the camera, lower if it feels jumpy)", 0, 30, (s.aimBoost * 100).roundToInt(), "%") { s.aimBoost = it / 100f }
        slider("Aim acceleration (fast swipes turn extra fast)", 0, 100, (s.expo * 100).roundToInt(), "%") { s.expo = it / 100f }
        col.addView(CheckBox(a).apply { text = "Invert look up/down"; isChecked = s.invertPitch; setOnCheckedChangeListener { _, c -> s.invertPitch = c } })
        col.addView(TextView(a).apply { text = "BUTTONS"; textSize = 13f; alpha = 0.7f; letterSpacing = 0.15f; setPadding(0, 24, 0, 4) })
        col.addView(CheckBox(a).apply { text = "AIM button: tap to aim, tap again to stop (off = hold)"; isChecked = s.adsToggle; setOnCheckedChangeListener { _, c -> s.adsToggle = c } })
        col.addView(CheckBox(a).apply { text = "Second FIRE button on the left"; isChecked = s.leftFire; setOnCheckedChangeListener { _, c -> s.leftFire = c } })
        col.addView(CheckBox(a).apply { text = "Weapon wheel: tap to keep it open, tap again to close (off = hold)"; isChecked = s.wheelLatch; setOnCheckedChangeListener { _, c -> s.wheelLatch = c } })
        displaySettings(a, col, s)
        slider("Move stick dead zone", 0, 20, (s.deadzone * 100).roundToInt(), "%") { s.deadzone = it / 100f }
        col.addView(CheckBox(a).apply { text = "Rumble: vibrate when the game shakes the controller"; isChecked = s.rumbleOn; setOnCheckedChangeListener { _, c -> s.rumbleOn = c } })
        slider("Rumble strength", 20, 150, (s.rumbleStrength * 100).roundToInt(), "%") { s.rumbleStrength = it / 100f }
        col.addView(CheckBox(a).apply {
            text = "Cockpit mode: dim the utility buttons and hide the status line"
            isChecked = s.cockpitMode; setOnCheckedChangeListener { _, c -> s.cockpitMode = c }
        })
        dialog = AlertDialog.Builder(a).setTitle("Shooter settings").setView(ScrollView(a).apply { addView(col) })
            .setPositiveButton("Done", null)
            .setOnDismissListener { settingsDialog = null; onClose() }
            .show()
        settingsDialog = dialog
    }

    /** Which buttons show and what they're called, which side the pedals go, and how big things are. */
    fun customizeLayout(a: Activity, s: Settings, onClose: () -> Unit) {
        val plane = s.mode == Protocol.MODE_PLANE
        val col = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(48, 24, 48, 24) }
        var dlg: AlertDialog? = null
        col.addView(Button(a).apply {
            text = "Edit on screen: drag, resize, fade, rotate"
            setOnClickListener { dlg?.dismiss(); settingsDialog?.dismiss(); onEditLayout?.invoke() }
        })
        val clip = a.getSystemService(Context.CLIPBOARD_SERVICE) as android.content.ClipboardManager
        col.addView(LinearLayout(a).apply {
            orientation = LinearLayout.HORIZONTAL
            addView(Button(a).apply {
                text = "Copy layout"
                setOnClickListener {
                    val o = org.json.JSONObject().put("schemaVersion", 1).put("mode", s.mode).put("layout", s.layout)
                    clip.setPrimaryClip(android.content.ClipData.newPlainText("Virtual Steering layout", o.toString()))
                    android.widget.Toast.makeText(a, "Layout copied. Paste it anywhere to share or back it up.", android.widget.Toast.LENGTH_SHORT).show()
                }
            }, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f))
            addView(Button(a).apply {
                text = "Paste layout"
                setOnClickListener {
                    val msg = try {
                        val t = clip.primaryClip?.getItemAt(0)?.text?.toString() ?: ""
                        val o = org.json.JSONObject(t)
                        val lay = o.getString("layout")
                        if (lay.isNotEmpty()) org.json.JSONObject(lay)   // must parse
                        if (o.optInt("mode", s.mode) != s.mode) "That layout is for another mode (car / plane / shooter)."
                        else { s.layout = lay; "Layout imported." }
                    } catch (_: Exception) { "The clipboard has no Virtual Steering layout." }
                    android.widget.Toast.makeText(a, msg, android.widget.Toast.LENGTH_SHORT).show()
                }
            }, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f))
        })

        col.addView(Button(a).apply {
            text = "Custom actions: make your own buttons"
            setOnClickListener { ActionDialogs.manage(a, s) { /* the screen rebuilds when this window closes */ } }
        })
        if (s.mode != Protocol.MODE_SHOOTER) col.addView(CheckBox(a).apply {
            text = if (plane) "Swap sides (throttle on the right, brakes on the left)"
                   else if (s.touchSteering) "Swap sides (pedals on the left, touch wheel on the right)"
                   else "Swap sides (gas on the left, brake on the right)"
            isChecked = s.swapSides
            setOnCheckedChangeListener { _, c -> s.swapSides = c }
        })
        if (s.mode != Protocol.MODE_SHOOTER) addSlider(a, col, if (plane) "Throttle / brake width" else "Pedal width", 12, 30,
            (s.pedalWidth * 100).roundToInt(), "% of screen") { s.pedalWidth = it / 100f }
        addSlider(a, col, "Button row height", 8, 22, (s.buttonHeight * 100).roundToInt(), "% of screen") { s.buttonHeight = it / 100f }

        col.addView(TextView(a).apply {
            text = "Buttons: tick to show, tap the name to rename"
            textSize = 16f; setPadding(0, 32, 0, 8)
        })
        for (b in Layouts.buttons(s.mode)) {
            val row = LinearLayout(a).apply { orientation = LinearLayout.HORIZONTAL }
            row.addView(CheckBox(a).apply {
                isChecked = s.buttonShown(b)
                setOnCheckedChangeListener { _, c -> s.setButtonShown(b, c) }
            })
            row.addView(EditText(a).apply {
                setText(s.buttonLabel(b))
                hint = b.label
                isSingleLine = true
                addTextChangedListener(object : TextWatcher {
                    override fun afterTextChanged(e: Editable?) { s.setButtonLabel(b, e?.toString() ?: "") }
                    override fun beforeTextChanged(t: CharSequence?, st: Int, c: Int, af: Int) {}
                    override fun onTextChanged(t: CharSequence?, st: Int, b4: Int, c: Int) {}
                })
            }, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f))
            row.addView(bitSpinner(a, s.buttonBit(b)) { s.setButtonBit(b, it) })
            col.addView(row)
        }

        dlg = AlertDialog.Builder(a)
            .setTitle(when (s.mode) { Protocol.MODE_PLANE -> "Plane layout"; Protocol.MODE_SHOOTER -> "Shooter layout"; else -> "Car layout" })
            .setView(ScrollView(a).apply { addView(col) })
            .setPositiveButton("Done", null)
            .setNeutralButton("Reset") { _, _ ->
                s.swapSides = false; s.pedalWidth = 0.19f; s.buttonHeight = 0.15f; s.layout = ""
                for (b in Layouts.buttons(s.mode)) { s.setButtonShown(b, b.shownByDefault); s.setButtonLabel(b, ""); s.setButtonBit(b, b.bit) }
            }
            .setOnDismissListener { onClose() }
            .show()
    }

    val ALL_BITS = listOf(Protocol.A, Protocol.B, Protocol.X, Protocol.Y, Protocol.LB, Protocol.RB, Protocol.BACK, Protocol.START,
        Protocol.D_UP, Protocol.D_DOWN, Protocol.D_LEFT, Protocol.D_RIGHT, Protocol.L_THUMB, Protocol.R_THUMB,
        Protocol.LT, Protocol.RT, Protocol.LB or Protocol.RB, Protocol.L_THUMB or Protocol.R_THUMB)

    private fun both(bits: Int): String = (0..17).map { 1 shl it }.filter { bits and it != 0 }
        .let { l -> if (l.size < 2) "" else l.joinToString(" + ") { xboxName(it).removeSuffix(" click") } }

    /** Display choices both settings windows share: AMOLED mode and key signs. */
    private fun displaySettings(a: Activity, col: LinearLayout, s: Settings) {
        col.addView(CheckBox(a).apply {
            text = "AMOLED mode: pure black background, saves battery and shifts slightly against burn-in"
            isChecked = s.amoled; setOnCheckedChangeListener { _, c -> s.amoled = c; Ui.amoled = c }
        })
        col.addView(TextView(a).apply { text = "Key signs on the buttons"; textSize = 15f; setPadding(0, 16, 0, 0) })
        col.addView(android.widget.RadioGroup(a).apply {
            orientation = LinearLayout.HORIZONTAL
            listOf("Automatic", "Always Xbox", "Off").forEachIndexed { i, n ->
                addView(android.widget.RadioButton(a).apply { text = n; id = 400 + i; isChecked = s.keyHints == i })
            }
            setOnCheckedChangeListener { _, id -> s.keyHints = id - 400 }
        })
        col.addView(TextView(a).apply { text = "Automatic shows Xbox buttons, or keyboard keys while the PC app is set to keyboard output."; textSize = 12f; alpha = 0.7f })
    }

    /** Dropdown of Xbox buttons; calls [onPick] with the chosen bit. */
    fun bitSpinner(a: Activity, current: Int, withNone: Boolean = false, onPick: (Int) -> Unit) = android.widget.Spinner(a).apply {
        // An unusual combination stays in the list as it is, instead of silently turning into A.
        val bits = (if (withNone) listOf(0) else listOf()) + ALL_BITS + (if (current != 0 && current !in ALL_BITS) listOf(current) else listOf())
        var now = current
        adapter = android.widget.ArrayAdapter(a, android.R.layout.simple_spinner_dropdown_item, bits.map { xboxName(it) })
        setSelection(bits.indexOf(current).coerceAtLeast(0))
        onItemSelectedListener = object : android.widget.AdapterView.OnItemSelectedListener {
            override fun onItemSelected(p: android.widget.AdapterView<*>?, v: View?, pos: Int, id: Long) { if (bits[pos] != now) { now = bits[pos]; onPick(now) } }
            override fun onNothingSelected(p: android.widget.AdapterView<*>?) {}
        }
    }

    /** Which Xbox button a bit maps to, shown next to each button so game remapping is easy. */
    fun xboxName(bit: Int) = when (bit) {
        Protocol.A -> "A"; Protocol.B -> "B"; Protocol.X -> "X"; Protocol.Y -> "Y"
        Protocol.LB -> "LB"; Protocol.RB -> "RB"; Protocol.BACK -> "Back"; Protocol.START -> "Start"
        Protocol.D_UP -> "D-pad ↑"; Protocol.D_DOWN -> "D-pad ↓"; Protocol.D_LEFT -> "D-pad ←"; Protocol.D_RIGHT -> "D-pad →"
        Protocol.L_THUMB -> "L-stick click"; Protocol.R_THUMB -> "R-stick click"
        Protocol.LT -> "LT"; Protocol.RT -> "RT"; 0 -> "None"
        else -> both(bit)
    }

    /** Two presses: a light one and a firm one. Records the finger's contact size for each. */
    fun calibratePressure(a: Activity, s: Settings, onDone: () -> Unit) {
        val pad = PressPad(a)
        val info = TextView(a).apply { textSize = 17f; setPadding(48, 24, 48, 12) }
        val col = LinearLayout(a).apply {
            orientation = LinearLayout.VERTICAL
            addView(info)
            addView(pad, LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, (a.resources.displayMetrics.heightPixels * 0.45f).toInt()))
        }
        var light = 0f
        info.text = "Step 1 of 2: with your THUMB, press the pad LIGHTLY (like barely pressing gas), hold a second, then lift."
        val dialog = AlertDialog.Builder(a).setTitle("Pressure calibration").setView(col)
            .setNegativeButton("Cancel", null).setOnDismissListener { onDone() }.show()
        pad.onRelease = { size ->
            if (light == 0f) {
                light = size
                info.text = "Step 2 of 2: now press FIRMLY (push hard, flatten your thumb), hold a second, then lift."
            } else if (size < light * 1.15f) {
                light = 0f
                info.text = "The screen didn't see a difference between light and firm. Try again: Step 1, press LIGHTLY…\n" +
                    "(If it keeps failing, turn pressure off in settings and use slide mode.)"
            } else {
                s.pressLight = light
                s.pressFirm = size
                dialog.dismiss()
            }
        }
    }

    /** Graph of the steering response curve (dead zone + soft center), redrawn as the sliders move. */
    @SuppressLint("ViewConstructor")
    private class CurveView(context: Context, private val s: Settings) : View(context) {
        private val grid = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(60, 255, 255, 255); strokeWidth = 2f }
        private val line = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Color.rgb(64, 196, 255); strokeWidth = 6f; style = Paint.Style.STROKE; strokeCap = Paint.Cap.ROUND
        }
        private val label = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(150, 255, 255, 255); textSize = 26f }
        private val path = android.graphics.Path()

        override fun onDraw(c: Canvas) {
            val w = width.toFloat(); val h = height.toFloat(); val pad = 12f
            c.drawLine(pad, h / 2, w - pad, h / 2, grid)
            c.drawLine(w / 2, pad, w / 2, h - pad, grid)
            c.drawLine(pad, h - pad, w - pad, pad, grid)          // straight line = no curve, for comparison
            path.reset()
            for (i in 0..100) {
                val x = -1f + i / 50f
                val px = pad + (x + 1f) / 2f * (w - 2 * pad)
                val py = h - pad - (s.shape(x) + 1f) / 2f * (h - 2 * pad)
                if (i == 0) path.moveTo(px, py) else path.lineTo(px, py)
            }
            c.drawPath(path, line)
            c.drawText("your turn →", w - pad - 150f, h / 2 + 32f, label)
            c.drawText("game steer ↑", w / 2 + 10f, pad + 24f, label)
        }
    }

    /** Pad that reports the largest contact size seen during one press. */
    @SuppressLint("ViewConstructor")
    private class PressPad(context: Context) : View(context) {
        var onRelease: (Float) -> Unit = {}
        private var peak = 0f
        private var current = 0f
        private val paint = Paint(Paint.ANTI_ALIAS_FLAG)

        @SuppressLint("ClickableViewAccessibility")
        override fun onTouchEvent(e: MotionEvent): Boolean {
            when (e.actionMasked) {
                MotionEvent.ACTION_DOWN -> { peak = 0f; current = 0f }
                MotionEvent.ACTION_MOVE -> {}
                MotionEvent.ACTION_UP -> { onRelease(peak); current = 0f; invalidate(); return true }
                else -> return true
            }
            current = ControlView.touchSize(e, 0)
            peak = max(peak, current)
            invalidate()
            return true
        }

        override fun onDraw(c: Canvas) {
            paint.color = Color.rgb(40, 44, 52)
            c.drawRect(24f, 24f, width - 24f, height - 24f, paint)
            paint.color = Color.rgb(64, 196, 255)
            c.drawCircle(width / 2f, height / 2f, current * 0.8f, paint)
            paint.color = Color.WHITE
            paint.textSize = 40f
            paint.textAlign = Paint.Align.CENTER
            c.drawText(if (current > 0) "contact size ${current.roundToInt()}" else "press here", width / 2f, height - 60f, paint)
        }
    }
}
