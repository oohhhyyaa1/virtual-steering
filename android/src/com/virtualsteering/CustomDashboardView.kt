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
import kotlin.math.abs
import kotlin.math.min

/**
 * A user-built dashboard: widgets placed in normalized coordinates, drawn from live telemetry (live mode) or moved, resized and
 * configured (edit mode). Editing works on a copy; [onSave] is called when the user finishes, never while drawing. A value the
 * game does not report shows "--", never zero. The factory dashboard is DashboardView; this view never touches it.
 */
@SuppressLint("ViewConstructor")
class CustomDashboardView(
    context: Context,
    private var dash: Dashboard,
    private val settings: Settings,
    private val telemetry: () -> Telemetry?,
    private val status: () -> String,
    private val onDrive: () -> Unit,
    private val onChoose: () -> Unit,
    private val onSave: (Dashboard) -> Unit,
    private val onConfigure: (Widget, (Widget) -> Unit) -> Unit,
    private val onAdd: ((Widget) -> Unit) -> Unit,
) : View(context) {
    private val dp = resources.displayMetrics.density
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val stroke = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeCap = Paint.Cap.ROUND }
    private val text = Paint(Paint.ANTI_ALIAS_FLAG)
    private val mono = Typeface.create(Typeface.MONOSPACE, Typeface.BOLD)
    private val bold = Typeface.create("sans-serif-condensed", Typeface.BOLD)
    private val rect = RectF()
    private val arc = RectF()
    private var bg: Shader? = null

    var editing = false; private set
    private var selected: String? = null
    private var dragMode = 0           // 0 none, 1 move, 2 resize
    private var lastX = 0f; private var lastY = 0f
    private val btns = ArrayList<Pair<RectF, () -> Unit>>()
    // Per-widget drawing state, so a frame allocates nothing: the smoothed value and the text last made from it.
    private val shown = HashMap<String, Float>()
    private val cache = HashMap<String, Pair<Float, String>>()

    override fun onSizeChanged(w: Int, h: Int, ow: Int, oh: Int) { bg = LinearGradient(0f, 0f, 0f, h.toFloat(), Ui.BG_TOP, Ui.BG_BOTTOM, Shader.TileMode.CLAMP) }

    // ---------------- editing operations ----------------
    private fun update(w: Widget) { dash = dash.with(widgets = dash.widgets.map { if (it.id == w.id) w else it }); invalidate() }
    private fun selectedWidget() = dash.widgets.firstOrNull { it.id == selected }
    private fun addWidget() {
        if (dash.widgets.size >= DashboardLimits.MAX_WIDGETS) return
        onAdd { w -> dash = dash.with(widgets = dash.widgets + w.copy(id = newId())); selected = dash.widgets.last().id; invalidate() }
    }
    private fun newId(): String { var i = dash.widgets.size + 1; while (dash.widgets.any { it.id == "w$i" }) i++; return "w$i" }
    private fun duplicate() {
        val s = selectedWidget() ?: return
        if (dash.widgets.size >= DashboardLimits.MAX_WIDGETS) return
        val r = DashboardGeometry.clampRect(s.x + 0.03f, s.y + 0.03f, s.w, s.h)
        dash = dash.with(widgets = dash.widgets + s.copy(id = newId(), x = r[0], y = r[1])); selected = dash.widgets.last().id; invalidate()
    }
    private fun delete() { val s = selected ?: return; dash = dash.with(widgets = dash.widgets.filter { it.id != s }); selected = null; invalidate() }
    private fun configure() { val s = selectedWidget() ?: return; onConfigure(s) { update(it) } }
    fun startEditing() { editing = true; invalidate() }
    fun finishEditing() { editing = false; selected = null; dragMode = 0; onSave(dash); invalidate() }
    fun current() = dash

    // ---------------- touch ----------------
    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(e: MotionEvent): Boolean {
        val top = 56 * dp; val areaH = (height - top).coerceAtLeast(1f)   // widgets live below the top bar
        val nx = e.x / width; val ny = (e.y - top) / areaH
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                lastX = e.x; lastY = e.y; dragMode = 0
                val b = btns.firstOrNull { it.first.contains(e.x, e.y) }
                if (b != null) { b.second(); return true }
                if (editing) {
                    val handle = 28 * dp / min(width.toFloat(), areaH)
                    val sel = selectedWidget()
                    if (sel != null && DashboardGeometry.onResizeHandle(sel, nx, ny, handle)) dragMode = 2
                    else {
                        val hit = DashboardGeometry.hit(dash.widgets, nx, ny)
                        selected = hit?.id
                        if (hit != null) dragMode = 1
                    }
                    invalidate()
                }
            }
            MotionEvent.ACTION_MOVE -> if (editing && dragMode != 0) {
                val s = selectedWidget()
                if (s != null) {
                    val dx = (e.x - lastX) / width; val dy = (e.y - lastY) / areaH
                    update(if (dragMode == 1) DashboardGeometry.move(s, dx, dy) else DashboardGeometry.resize(s, dx, dy))
                }
                lastX = e.x; lastY = e.y
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                if (editing && dragMode != 0) selectedWidget()?.let { s ->   // settle on a grid so layouts line up
                    val r = DashboardGeometry.clampRect(DashboardGeometry.snap(s.x), DashboardGeometry.snap(s.y), DashboardGeometry.snap(s.w), DashboardGeometry.snap(s.h))
                    update(s.copy(x = r[0], y = r[1], w = r[2], h = r[3]))
                }
                dragMode = 0
            }
        }
        return true
    }

    // ---------------- drawing ----------------
    private fun t(size: Float, color: Int, face: Typeface = bold, align: Paint.Align = Paint.Align.CENTER) {
        text.textSize = size; text.color = color; text.typeface = face; text.textAlign = align
    }

    private fun pill(c: Canvas, x: Float, label: String, active: Boolean = false, action: () -> Unit): Float {
        val w = (text.apply { textSize = 12 * dp; typeface = bold }.measureText(label) + 28 * dp).coerceAtLeast(70 * dp)
        rect.set(x, 12 * dp, x + w, 44 * dp)
        fill.color = if (active) Ui.ACCENT_DARK else Ui.CARD; c.drawRect(rect, fill)
        stroke.color = Ui.CARD_STROKE; stroke.strokeWidth = 1.2f * dp; c.drawRect(rect, stroke)
        t(12 * dp, Color.WHITE); c.drawText(label, rect.centerX(), rect.centerY() + 4.5f * dp, text)
        btns += RectF(rect) to action
        return x + w + 8 * dp
    }

    override fun onDraw(c: Canvas) {
        val w = width.toFloat(); val h = height.toFloat()
        fill.shader = bg; c.drawRect(0f, 0f, w, h, fill); fill.shader = null
        btns.clear()
        var x = 12 * dp
        if (editing) {
            x = pill(c, x, "DONE", true) { finishEditing() }
            x = pill(c, x, "+ ADD") { addWidget() }
            if (selected != null) {
                x = pill(c, x, "SETTINGS") { configure() }
                x = pill(c, x, "COPY") { duplicate() }
                x = pill(c, x, "DELETE") { delete() }
            }
            t(11 * dp, Ui.TEXT_DIM, Typeface.DEFAULT, Paint.Align.LEFT)
            if (width - x > 120 * dp) c.drawText(if (selected == null) "Tap a widget, drag to move, drag its corner to resize" else dash.widgets.firstOrNull { it.id == selected }?.let { "${it.type.label}: ${TelemetryFields.get(it.field)?.label ?: it.field}" } ?: "", x + 4 * dp, 33 * dp, text)
        } else {
            x = pill(c, x, "DRIVE") { onDrive() }
            x = pill(c, x, dash.name.uppercase().take(22)) { onChoose() }
            x = pill(c, x, "EDIT") { startEditing() }
            t(12 * dp, Ui.TEXT_DIM, Typeface.DEFAULT, Paint.Align.RIGHT)
            c.drawText(status(), w - 14 * dp, 33 * dp, text)
        }

        val tm = telemetry()
        val top = 56 * dp
        for (wd in dash.widgets) {
            // the widget area starts below the top bar: normalized y maps into the remaining height
            rect.set(wd.x * w, top + wd.y * (h - top), (wd.x + wd.w) * w, top + (wd.y + wd.h) * (h - top))
            drawWidget(c, wd, rect, tm)
            if (editing) {
                val sel = wd.id == selected
                stroke.color = if (sel) Ui.ACCENT else Color.argb(90, 255, 255, 255); stroke.strokeWidth = (if (sel) 2.5f else 1f) * dp
                c.drawRect(rect, stroke)
                if (sel) { fill.color = Ui.ACCENT; c.drawCircle(rect.right, rect.bottom, 9 * dp, fill) }
            }
        }
        if (!editing && tm == null) { t(13 * dp, Ui.TEXT_DIM, Typeface.DEFAULT, Paint.Align.LEFT); c.drawText("Waiting for game telemetry", x + 6 * dp, 33 * dp, text) }
        if (tm == null || editing) postInvalidateDelayed(100) else postInvalidateOnAnimation()
    }

    private fun value(wd: Widget, tm: Telemetry?): Float? = if (tm == null) null else TelemetryFields.get(wd.field)?.read(tm)

    private fun shownValue(wd: Widget, v: Float): Float {
        val old = shown[wd.id]; val n = if (old == null) v else old + (v - old) * 0.4f   // soft needles, no flicker
        shown[wd.id] = n; return n
    }

    private fun label(wd: Widget): String = wd.label.ifEmpty { TelemetryFields.get(wd.field)?.label?.uppercase() ?: wd.field }

    /** The text for a value, rebuilt only when the number changed (formatting allocates). */
    private fun fmt(wd: Widget, f: TField, v: Float): String {
        val key = wd.id + "|" + wd.unit + wd.decimals
        val c = cache[key]
        if (c != null && c.first == v) return c.second
        val s = TelemetryFields.format(f, v, wd.unit.ifEmpty { TelemetryFields.defaultUnit(f, settings.mph) }, wd.decimals)
        cache[key] = v to s; return s
    }

    private fun unitText(wd: Widget, f: TField) = TelemetryFields.unitLabel(f, wd.unit.ifEmpty { TelemetryFields.defaultUnit(f, settings.mph) })

    private fun panel(c: Canvas, wd: Widget, r: RectF) {
        if (wd.background) { fill.color = Ui.CARD; c.drawRect(r, fill) }
        if (wd.border) { stroke.color = Ui.CARD_STROKE; stroke.strokeWidth = 1.2f * dp; c.drawRect(r, stroke) }
    }

    private fun warnColor(wd: Widget, display: Float, normal: Int): Int =
        if ((wd.warnAbove != null && display > wd.warnAbove) || (wd.warnBelow != null && display < wd.warnBelow)) Ui.BRAKE else normal

    private fun drawWidget(c: Canvas, wd: Widget, r: RectF, tm: Telemetry?) {
        val f = TelemetryFields.get(wd.field)
        val raw = value(wd, tm)
        panel(c, wd, r)
        val unit = wd.unit.ifEmpty { if (f != null) TelemetryFields.defaultUnit(f, settings.mph) else "" }
        val display = if (f != null && raw != null) when (f.kind) { FieldKind.PERCENT -> raw * 100f; FieldKind.NUMBER -> TelemetryFields.convert(f, raw, unit); else -> raw } else null
        val cx = r.centerX(); val pad = 6 * dp
        when (wd.type) {
            WType.DIGITAL -> {
                if (wd.showLabel) { t(10 * dp * min(wd.fontScale, 1.6f), Ui.TEXT_DIM); c.drawText(label(wd), cx, r.top + 15 * dp, text) }
                val s = if (f != null && raw != null) fmt(wd, f, shownIfNumeric(wd, f, raw)) else "--"
                val size = (wd.fontScale * min(r.height() * 0.5f, r.width() / (s.length.coerceAtLeast(2) * 0.62f))).coerceAtMost(110 * dp)
                t(size, if (raw == null) Ui.TEXT_DIM else warnColor(wd, display ?: 0f, Color.WHITE), mono); c.drawText(s, cx, r.centerY() + size * 0.34f + (if (wd.showLabel) 6 * dp else 0f), text)
                val u = if (f != null && raw != null) unitText(wd, f) else ""
                if (u.isNotEmpty() && r.height() > 60 * dp) { t(10 * dp, Ui.TEXT_DIM); c.drawText(u, cx, r.bottom - 6 * dp, text) }
            }
            WType.GAUGE -> {
                val lo = wd.min; val hi = if (wd.max > wd.min) wd.max else f?.defaultMax ?: 100f
                val rad = (min(r.width(), r.height()) / 2f - pad - 8 * dp).coerceAtLeast(10 * dp)
                arc.set(cx - rad, r.centerY() - rad, cx + rad, r.centerY() + rad)
                stroke.strokeWidth = (rad * 0.16f).coerceIn(4 * dp, 14 * dp); stroke.color = Color.argb(60, 130, 144, 164); c.drawArc(arc, 135f, 270f, false, stroke)
                if (display != null) {
                    val d = shownValue(wd, display); val ratio = ((d - lo) / (hi - lo)).coerceIn(0f, 1f)
                    stroke.color = warnColor(wd, display, if (ratio > 0.9f) Ui.BRAKE else if (ratio > 0.75f) Ui.WARN else Ui.ACCENT_DARK)
                    c.drawArc(arc, 135f, 270f * ratio, false, stroke)
                }
                val s = if (f != null && raw != null) fmt(wd, f, shownIfNumeric(wd, f, raw)) else "--"
                t(wd.fontScale * rad * 0.55f, if (raw == null) Ui.TEXT_DIM else Color.WHITE, mono); c.drawText(s, cx, r.centerY() + rad * 0.2f, text)
                if (wd.showLabel) { t(10 * dp, Ui.TEXT_DIM); c.drawText(label(wd) + if (f != null && unitText(wd, f).isNotEmpty()) "  " + unitText(wd, f) else "", cx, r.centerY() + rad * 0.62f, text) }
            }
            WType.BAR -> {
                val lo = if (wd.max > wd.min) wd.min else f?.defaultMin ?: 0f; val hi = if (wd.max > wd.min) wd.max else f?.defaultMax ?: 1f
                val bh = (r.height() * 0.4f).coerceIn(6 * dp, 28 * dp); val by = r.centerY() + (if (wd.showLabel) 6 * dp else 0f)
                rect2.set(r.left + pad, by - bh / 2, r.right - pad, by + bh / 2)
                fill.color = Color.argb(50, 130, 144, 164); c.drawRect(rect2, fill)
                if (display != null) {
                    val v = shownValue(wd, f!!.let { if (it.kind == FieldKind.PERCENT) raw!! else display }); val l = if (f.kind == FieldKind.PERCENT) f.defaultMin else lo; val h2 = if (f.kind == FieldKind.PERCENT) f.defaultMax else hi
                    val ratio = ((v - l) / (h2 - l)).coerceIn(0f, 1f)
                    fill.color = warnColor(wd, display, when (wd.field) { "throttle" -> Ui.GAS; "brake" -> Ui.BRAKE; else -> Ui.ACCENT_DARK })
                    if (l < 0f) { val mid = rect2.centerX(); val xx = rect2.left + rect2.width() * ratio; c.drawRect(min(mid, xx), rect2.top, kotlin.math.max(mid, xx), rect2.bottom, fill) }
                    else c.drawRect(rect2.left, rect2.top, rect2.left + rect2.width() * ratio, rect2.bottom, fill)
                }
                if (wd.showLabel) { t(10 * dp, Ui.TEXT_DIM, bold, Paint.Align.LEFT); c.drawText(label(wd) + if (raw != null && f != null) "  " + fmt(wd, f, raw) + unitText(wd, f) else "", r.left + pad, rect2.top - 5 * dp, text) }
            }
            WType.SHIFT -> {
                val rpm = tm?.takeIf { it.has(Telemetry.RPM) && it.has(Telemetry.MAX_RPM) && it.maxRpm > 0f }
                val n = 15; val lw = r.width() / n
                val ratio = if (rpm != null) (rpm.rpm / rpm.maxRpm).coerceIn(0f, 1.05f) else 0f
                val flash = ratio > 0.97f && (System.currentTimeMillis() / 90) % 2 == 0L
                for (i in 0 until n) {
                    val th = 0.62f + 0.35f * i / (n - 1)
                    fill.color = when { i < 5 -> Ui.GAS; i < 10 -> Ui.WARN; else -> Ui.BRAKE }
                    fill.alpha = if (rpm != null && (if (ratio > 0.97f) flash else ratio >= th)) 255 else 34
                    c.drawRect(r.left + lw * (i + 0.12f), r.top, r.left + lw * (i + 0.88f), r.bottom, fill)
                }
                fill.alpha = 255
            }
            WType.GEAR -> {
                val s = if (f != null && raw != null) fmt(wd, f, raw) else "-"
                if (wd.showLabel) { t(10 * dp, Ui.TEXT_DIM); c.drawText(label(wd), cx, r.top + 15 * dp, text) }
                val size = wd.fontScale * min(r.height() * 0.7f, r.width() * 0.8f)
                t(size, if (raw == null) Ui.TEXT_DIM else Ui.ACCENT, bold); c.drawText(s, cx, r.centerY() + size * 0.34f + (if (wd.showLabel) 6 * dp else 0f), text)
            }
            WType.INDICATOR -> {
                val on = raw != null && raw >= 0.5f
                if (on) { fill.color = Ui.WARN; fill.alpha = 200; c.drawRect(r, fill); fill.alpha = 255 }
                t(wd.fontScale * min(r.height() * 0.4f, 24 * dp), if (on) Color.BLACK else if (raw == null) Ui.TEXT_DIM else Color.WHITE, bold)
                c.drawText(label(wd), cx, r.centerY() + 6 * dp * wd.fontScale, text)
            }
            WType.TYRES -> {
                val ids = arrayOf("tyreFL", "tyreFR", "tyreRL", "tyreRR"); val tf = TelemetryFields.get("tyreFL")!!
                val cw = r.width() / 2; val ch = r.height() / 2
                for (i in 0..3) {
                    val v = tm?.let { TelemetryFields.get(ids[i])?.read(it) }
                    val s = if (v != null) TelemetryFields.format(tf, v, wd.unit.ifEmpty { "c" }, 0) else "--"
                    t(wd.fontScale * min(ch * 0.5f, 30 * dp), if (v == null) Ui.TEXT_DIM else warnColor(wd, TelemetryFields.convert(tf, v ?: 0f, wd.unit.ifEmpty { "c" }), Color.WHITE), mono)
                    c.drawText(s, r.left + cw * (i % 2) + cw / 2, r.top + ch * (i / 2) + ch * 0.62f, text)
                }
            }
        }
    }
    private val rect2 = RectF()
    /** Time and gear are shown as given; plain numbers are smoothed a little so they do not flicker. */
    private fun shownIfNumeric(wd: Widget, f: TField, raw: Float): Float = if (f.kind == FieldKind.NUMBER && f.id != "lap" && f.id != "position") { val d = shownValue(wd, raw); Math.rint(d.toDouble()).toFloat().let { if (abs(it - raw) < 1f) raw else d } } else raw
}
