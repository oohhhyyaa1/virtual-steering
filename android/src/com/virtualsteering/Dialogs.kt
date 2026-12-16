package com.virtualsteering

import android.annotation.SuppressLint
import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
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

    fun settings(a: Activity, s: Settings, onClose: () -> Unit) {
        val plane = s.mode == Protocol.MODE_PLANE
        val col = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(48, 24, 48, 24) }
        fun slider(label: String, min: Int, max: Int, value: Int, unit: String, set: (Int) -> Unit) =
            addSlider(a, col, label, min, max, value, unit, set)

        col.addView(Button(a).apply {
            text = "Customize layout (buttons, sides, sizes)"
            setOnClickListener { customizeLayout(a, s, onClose) }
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
        slider("Dead zone", 0, 20, (s.deadzone * 100).roundToInt(), "%") { s.deadzone = it / 100f; curve.invalidate() }
        slider("Soft center (expo)", 0, 100, (s.expo * 100).roundToInt(), "%") { s.expo = it / 100f; curve.invalidate() }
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
        col.addView(CheckBox(a).apply {
            text = "Pressure-sensitive pedals (press harder = more). Off = slide up for more."
            isChecked = s.pedalPressure
            setOnCheckedChangeListener { _, c -> s.pedalPressure = c }
        })
        col.addView(Button(a).apply {
            text = if (s.pressureCalibrated) "Recalibrate pressure" else "Calibrate pressure"
            setOnClickListener { calibratePressure(a, s) {} }
        })

        AlertDialog.Builder(a)
            .setTitle(if (plane) "Plane settings" else "Car settings")
            .setView(ScrollView(a).apply { addView(col) })
            .setPositiveButton("Done", null)
            .setOnDismissListener { onClose() }
            .show()
    }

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

    /** Which buttons show and what they're called, which side the pedals go, and how big things are. */
    fun customizeLayout(a: Activity, s: Settings, onClose: () -> Unit) {
        val plane = s.mode == Protocol.MODE_PLANE
        val col = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(48, 24, 48, 24) }

        col.addView(CheckBox(a).apply {
            text = if (plane) "Swap sides (throttle on the right, brakes on the left)"
                   else if (s.touchSteering) "Swap sides (pedals on the left, touch wheel on the right)"
                   else "Swap sides (gas on the left, brake on the right)"
            isChecked = s.swapSides
            setOnCheckedChangeListener { _, c -> s.swapSides = c }
        })
        addSlider(a, col, if (plane) "Throttle / brake width" else "Pedal width", 12, 30,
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
            row.addView(TextView(a).apply { text = xboxName(b.bit); textSize = 12f; alpha = 0.6f; setPadding(16, 0, 0, 0) })
            col.addView(row)
        }

        AlertDialog.Builder(a)
            .setTitle(if (plane) "Plane layout" else "Car layout")
            .setView(ScrollView(a).apply { addView(col) })
            .setPositiveButton("Done", null)
            .setNeutralButton("Reset") { _, _ ->
                s.swapSides = false; s.pedalWidth = 0.19f; s.buttonHeight = 0.15f
                for (b in Layouts.buttons(s.mode)) { s.setButtonShown(b, b.shownByDefault); s.setButtonLabel(b, "") }
            }
            .setOnDismissListener { onClose() }
            .show()
    }

    /** Which Xbox button a bit maps to, shown next to each button so game remapping is easy. */
    private fun xboxName(bit: Int) = when (bit) {
        Protocol.A -> "A"; Protocol.B -> "B"; Protocol.X -> "X"; Protocol.Y -> "Y"
        Protocol.LB -> "LB"; Protocol.RB -> "RB"; Protocol.BACK -> "Back"; Protocol.START -> "Start"
        Protocol.D_UP -> "D-pad ↑"; Protocol.D_DOWN -> "D-pad ↓"; Protocol.D_LEFT -> "D-pad ←"; Protocol.D_RIGHT -> "D-pad →"
        Protocol.L_THUMB -> "L-stick click"; Protocol.R_THUMB -> "R-stick click"
        else -> ""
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
            c.drawRoundRect(24f, 24f, width - 24f, height - 24f, 32f, 32f, paint)
            paint.color = Color.rgb(64, 196, 255)
            c.drawCircle(width / 2f, height / 2f, current * 0.8f, paint)
            paint.color = Color.WHITE
            paint.textSize = 40f
            paint.textAlign = Paint.Align.CENTER
            c.drawText(if (current > 0) "contact size ${current.roundToInt()}" else "press here", width / 2f, height - 60f, paint)
        }
    }
}
