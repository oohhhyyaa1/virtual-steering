package com.virtualsteering

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface
import android.view.MotionEvent
import android.view.View
import kotlin.math.min

/**
 * Full-screen live dashboard (phone mounted next to the monitor). Shows only what the game actually reports:
 * a value the game doesn't provide is hidden, never shown as zero. Controls are paused while it is open.
 */
@SuppressLint("ViewConstructor")
class DashboardView(
    context: Context,
    private val settings: Settings,
    private val telemetry: () -> Telemetry?,
    private val status: () -> String,
    private val onDrive: () -> Unit,
    private val onChoose: () -> Unit = {},
) : View(context) {
    private val dp = resources.displayMetrics.density
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val stroke = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeCap = Paint.Cap.ROUND }
    private val text = Paint(Paint.ANTI_ALIAS_FLAG).apply { textAlign = Paint.Align.CENTER }
    private val mono = Typeface.create(Typeface.MONOSPACE, Typeface.BOLD)
    private val bold = Typeface.create("sans-serif-condensed", Typeface.BOLD)
    private val arc = RectF()
    private val driveBtn = RectF()
    private val unitBtn = RectF()
    private val chooseBtn = RectF()
    private var bg: Shader? = null
    private var shownSpeed = 0f
    private var shownRpm = 0f

    override fun onSizeChanged(w: Int, h: Int, ow: Int, oh: Int) {
        bg = LinearGradient(0f, 0f, 0f, h.toFloat(), Ui.BG_TOP, Ui.BG_BOTTOM, Shader.TileMode.CLAMP)
    }

    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(e: MotionEvent): Boolean {
        if (e.actionMasked == MotionEvent.ACTION_UP) {
            if (driveBtn.contains(e.x, e.y)) onDrive()
            else if (chooseBtn.contains(e.x, e.y)) onChoose()
            else if (unitBtn.contains(e.x, e.y)) settings.mph = !settings.mph
        }
        return true
    }

    private fun t(size: Float, color: Int, face: Typeface = bold, align: Paint.Align = Paint.Align.CENTER) {
        text.textSize = size * dp; text.color = color; text.typeface = face; text.textAlign = align
    }

    private fun pill(c: Canvas, r: RectF, label: String, active: Boolean = false) {
        fill.color = if (active) Ui.ACCENT_DARK else Ui.CARD
        c.drawRect(r, fill)
        stroke.color = Ui.CARD_STROKE; stroke.strokeWidth = 1.2f * dp
        c.drawRect(r, stroke)
        t(12f, Color.WHITE)
        c.drawText(label, r.centerX(), r.centerY() + 4.5f * dp, text)
    }

    override fun onDraw(c: Canvas) {
        val w = width.toFloat(); val h = height.toFloat()
        fill.shader = bg; c.drawRect(0f, 0f, w, h, fill); fill.shader = null

        // top bar
        driveBtn.set(16 * dp, 14 * dp, 112 * dp, 46 * dp)
        pill(c, driveBtn, "DRIVE")
        unitBtn.set(w - 112 * dp, 14 * dp, w - 16 * dp, 46 * dp)
        pill(c, unitBtn, if (settings.mph) "MPH" else "KM/H")
        t(12f, Ui.TEXT_DIM, Typeface.DEFAULT, Paint.Align.RIGHT)
        c.drawText(status(), unitBtn.left - 14 * dp, 35 * dp, text)
        chooseBtn.set(driveBtn.right + 8 * dp, 14 * dp, driveBtn.right + 148 * dp, 46 * dp)
        pill(c, chooseBtn, "DASHBOARDS")
        t(11f, Ui.TEXT_DIM, Typeface.DEFAULT, Paint.Align.LEFT)
        c.drawText("Controls paused", chooseBtn.right + 14 * dp, 35 * dp, text)

        val tm = telemetry()
        if (tm == null) { drawEmpty(c, w, h); postInvalidateDelayed(100); return }

        // smooth the needles a little so numbers don't flicker
        if (tm.has(Telemetry.SPEED)) shownSpeed += (tm.speedMps - shownSpeed) * 0.35f
        if (tm.has(Telemetry.RPM)) shownRpm += (tm.rpm - shownRpm) * 0.45f
        val maxRpm = if (tm.has(Telemetry.MAX_RPM) && tm.maxRpm > 0) tm.maxRpm else 0f
        val ratio = if (maxRpm > 0) (shownRpm / maxRpm).coerceIn(0f, 1.05f) else 0f

        // shift lights
        if (tm.has(Telemetry.RPM) && maxRpm > 0) {
            val n = 15
            val lw = min(34 * dp, w * 0.5f / n)
            val x0 = w / 2 - n * lw / 2
            val flash = ratio > 0.97f && (System.currentTimeMillis() / 90) % 2 == 0L
            for (i in 0 until n) {
                val th = 0.62f + 0.35f * i / (n - 1)
                val col = when { i < 5 -> Ui.GAS; i < 10 -> Ui.WARN; else -> Ui.BRAKE }
                val lit = if (ratio > 0.97f) flash else ratio >= th
                fill.color = col; fill.alpha = if (lit) 255 else 34
                c.drawRect(x0 + lw * (i + 0.12f), 60 * dp, x0 + lw * (i + 0.88f), 72 * dp, fill)
            }
            fill.alpha = 255
        }

        // central speed / rpm gauge
        val cx = w / 2; val cy = h * 0.59f
        val rad = min(w * 0.22f, h * 0.32f)
        arc.set(cx - rad, cy - rad, cx + rad, cy + rad)
        stroke.strokeWidth = 12 * dp; stroke.color = Color.argb(60, 130, 144, 164)
        c.drawArc(arc, 135f, 270f, false, stroke)
        if (maxRpm > 0) {
            stroke.color = if (ratio > 0.9f) Ui.BRAKE else if (ratio > 0.75f) Ui.WARN else Ui.ACCENT_DARK
            c.drawArc(arc, 135f, 270f * ratio.coerceAtMost(1f), false, stroke)
        }
        if (tm.has(Telemetry.SPEED)) {
            val v = shownSpeed * if (settings.mph) 2.23694f else 3.6f
            t(min(rad * 0.62f / dp, 96f), Color.WHITE, mono)
            c.drawText("${v.toInt()}", cx, cy - rad * 0.05f, text)
            t(13f, Ui.TEXT_DIM)
            c.drawText(if (settings.mph) "MPH" else "KM/H", cx, cy + rad * 0.14f, text)
        }
        if (tm.has(Telemetry.GEAR)) {
            t(min(rad * 0.5f / dp, 72f), Ui.ACCENT, bold)
            c.drawText(when { tm.gear < 0 -> "R"; tm.gear == 0 -> "N"; else -> "${tm.gear}" }, cx, cy + rad * 0.62f, text)
        }
        if (tm.has(Telemetry.RPM)) {
            t(12f, Ui.TEXT_DIM, mono)
            c.drawText("${shownRpm.toInt()} RPM", cx, cy + rad * 0.86f, text)
        }

        // side widgets: only those the game reports
        val left = ArrayList<Pair<String, String>>()
        val right = ArrayList<Pair<String, String>>()
        if (tm.has(Telemetry.FUEL)) left += "FUEL" to if (tm.has(Telemetry.FUEL_CAP) && tm.fuelCap == 100f) "${tm.fuel.toInt()}%"
                                                     else if (tm.has(Telemetry.FUEL_CAP) && tm.fuelCap > 0) "%.1f L".format(tm.fuel) + "  ${(tm.fuel / tm.fuelCap * 100).toInt()}%"
                                                     else "%.1f L".format(tm.fuel)
        if (tm.has(Telemetry.ENGINE_TEMP)) left += "WATER TEMP" to "${tm.engineTemp.toInt()}°C"
        if (tm.has(Telemetry.OIL_TEMP)) right += "OIL TEMP" to "${tm.oilTemp.toInt()}°C"
        if (tm.has(Telemetry.TYRES)) right += "TYRES °C" to tm.tyres.joinToString(" ") { it.toInt().toString() }
        if (tm.has(Telemetry.FLAGS)) {
            val f = listOfNotNull(if (tm.flags and Telemetry.FLAG_ABS != 0) "ABS" else null,
                if (tm.flags and Telemetry.FLAG_TC != 0) "TC" else null,
                if (tm.flags and Telemetry.FLAG_PIT != 0) "PIT LIMITER" else null,
                if (tm.flags and Telemetry.FLAG_OFFTRACK != 0) "OFF TRACK" else null)
            if (f.isNotEmpty()) right += "STATUS" to f.joinToString(" · ")
        }
        drawColumn(c, left, 28 * dp, Paint.Align.LEFT, h)
        drawColumn(c, right, w - 28 * dp, Paint.Align.RIGHT, h)

        // lap strip
        val strip = ArrayList<Pair<String, String>>()
        if (tm.has(Telemetry.LAP_TIME)) strip += "LAP TIME" to lap(tm.lapMs)
        if (tm.has(Telemetry.BEST_LAP)) strip += "BEST LAP" to lap(tm.bestLapMs)
        if (tm.has(Telemetry.LAST_LAP)) strip += "LAST LAP" to lap(tm.lastLapMs)
        if (tm.has(Telemetry.POSITION) && tm.position > 0) strip += "POS" to "P${tm.position}"
        if (tm.has(Telemetry.LAP)) strip += "LAP" to "${tm.lap}"
        if (strip.isNotEmpty()) {
            val y = h - 22 * dp
            val cw = w / strip.size
            strip.forEachIndexed { i, (k, v) ->
                val x = cw * (i + 0.5f)
                t(11f, Ui.TEXT_DIM); c.drawText(k, x, y - 26 * dp, text)
                t(22f, if (k == "BEST LAP") Ui.GAS else Color.WHITE, mono); c.drawText(v, x, y, text)
            }
        }
        postInvalidateOnAnimation()
    }

    private fun drawColumn(c: Canvas, items: List<Pair<String, String>>, x: Float, align: Paint.Align, h: Float) {
        var y = h * 0.3f
        for ((k, v) in items) {
            t(11f, Ui.TEXT_DIM, bold, align); c.drawText(k, x, y, text)
            t(30f, Color.WHITE, mono, align); c.drawText(v, x, y + 34 * dp, text)
            y += 76 * dp
        }
    }

    private fun drawEmpty(c: Canvas, w: Float, h: Float) {
        t(26f, Color.WHITE)
        c.drawText("No game telemetry", w / 2, h / 2 - 10 * dp, text)
        t(13f, Ui.TEXT_DIM, Typeface.DEFAULT)
        c.drawText("Start a supported game: Assetto Corsa, BeamNG.drive (OutGauge) or Forza (Data Out).", w / 2, h / 2 + 20 * dp, text)
        c.drawText("Needs the 2.0 PC app. Game setup steps are in Studio > Game Integrations.", w / 2, h / 2 + 42 * dp, text)
    }

    private fun lap(ms: Long) = "%d:%02d.%03d".format(ms / 60000, (ms / 1000) % 60, ms % 1000)
}
