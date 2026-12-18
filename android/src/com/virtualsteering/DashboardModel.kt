package com.virtualsteering

/**
 * Custom dashboards: a list of widgets placed in NORMALIZED coordinates (0..1 of the screen), so the same layout fits any phone
 * and either orientation. Pure Kotlin (tests: android/test/DashboardModelTest.kt). The original fixed dashboard is not stored
 * here: it stays the "factory" dashboard drawn by DashboardView and is always available.
 */
enum class WType(val label: String) {
    DIGITAL("Number"), GAUGE("Circular gauge"), BAR("Bar"), SHIFT("Shift lights"), GEAR("Gear"), INDICATOR("Status light"), TYRES("Tyre temperatures")
}

class Widget(
    val id: String, val type: WType, val field: String, val label: String,
    val x: Float, val y: Float, val w: Float, val h: Float,
    val showLabel: Boolean = true, val fontScale: Float = 1f,
    val min: Float = 0f, val max: Float = 0f,            // gauge / bar range in display units; max <= min = use the field's default
    val unit: String = "", val decimals: Int = 0,
    val background: Boolean = true, val border: Boolean = true,
    val warnAbove: Float? = null, val warnBelow: Float? = null,
) {
    fun copy(
        id: String = this.id, type: WType = this.type, field: String = this.field, label: String = this.label,
        x: Float = this.x, y: Float = this.y, w: Float = this.w, h: Float = this.h,
        showLabel: Boolean = this.showLabel, fontScale: Float = this.fontScale, min: Float = this.min, max: Float = this.max,
        unit: String = this.unit, decimals: Int = this.decimals, background: Boolean = this.background, border: Boolean = this.border,
        warnAbove: Float? = this.warnAbove, warnBelow: Float? = this.warnBelow, clearWarnAbove: Boolean = false, clearWarnBelow: Boolean = false,
    ) = Widget(id, type, field, label, x, y, w, h, showLabel, fontScale, min, max, unit, decimals, background, border,
        if (clearWarnAbove) null else warnAbove, if (clearWarnBelow) null else warnBelow)
}

class Dashboard(val id: String, val name: String, val widgets: List<Widget>, val version: Int = DashboardLimits.VERSION) {
    fun with(widgets: List<Widget> = this.widgets, name: String = this.name, id: String = this.id) = Dashboard(id, name, widgets, version)
}

object DashboardLimits {
    const val VERSION = 1
    const val MAX_WIDGETS = 40
    const val MAX_DASHBOARDS = 30
    const val MAX_NAME = 40
    const val MAX_LABEL = 24
    const val MIN_SIZE = 0.05f
    const val MAX_JSON = 64 * 1024
    const val FACTORY_ID = "factory"
}

/** Moving, resizing and hit-testing widgets in normalized space (used by the editor, tested without a phone). */
object DashboardGeometry {
    fun clampRect(x: Float, y: Float, w: Float, h: Float): FloatArray {
        val ww = w.coerceIn(DashboardLimits.MIN_SIZE, 1f); val hh = h.coerceIn(DashboardLimits.MIN_SIZE, 1f)
        return floatArrayOf(x.coerceIn(0f, 1f - ww), y.coerceIn(0f, 1f - hh), ww, hh)
    }
    fun move(wd: Widget, dx: Float, dy: Float): Widget { val r = clampRect(wd.x + dx, wd.y + dy, wd.w, wd.h); return wd.copy(x = r[0], y = r[1]) }
    /** Dragging the bottom-right corner by (dx, dy). */
    fun resize(wd: Widget, dx: Float, dy: Float): Widget { val r = clampRect(wd.x, wd.y, wd.w + dx, wd.h + dy); return wd.copy(w = r[2], h = r[3], x = r[0], y = r[1]) }
    fun snap(v: Float, grid: Float = 0.01f): Float = if (grid <= 0f) v else Math.round(v / grid) * grid
    /** The top-most widget under (px, py), later widgets are drawn on top. */
    fun hit(list: List<Widget>, px: Float, py: Float): Widget? = list.lastOrNull { px >= it.x && px <= it.x + it.w && py >= it.y && py <= it.y + it.h }
    fun onResizeHandle(wd: Widget, px: Float, py: Float, handle: Float): Boolean = px >= wd.x + wd.w - handle && px <= wd.x + wd.w + handle * 0.3f && py >= wd.y + wd.h - handle && py <= wd.y + wd.h + handle * 0.3f
    fun toPixels(wd: Widget, width: Int, height: Int): FloatArray = floatArrayOf(wd.x * width, wd.y * height, (wd.x + wd.w) * width, (wd.y + wd.h) * height)
}

object DashboardJson {
    class Result(val dashboard: Dashboard?, val warnings: List<String>, val error: String? = null)

    fun encode(d: Dashboard): String = JsonLite.write(mapOf(
        "schema" to "vs-dashboard", "version" to d.version, "id" to d.id, "name" to d.name,
        "widgets" to d.widgets.map { w ->
            val m = linkedMapOf<String, Any?>("id" to w.id, "type" to w.type.name, "field" to w.field, "label" to w.label,
                "x" to w.x, "y" to w.y, "w" to w.w, "h" to w.h, "showLabel" to w.showLabel, "font" to w.fontScale,
                "min" to w.min, "max" to w.max, "unit" to w.unit, "decimals" to w.decimals, "bg" to w.background, "border" to w.border)
            w.warnAbove?.let { m["warnAbove"] = it }; w.warnBelow?.let { m["warnBelow"] = it }
            m
        }))

    /** Reads untrusted text: everything is validated and clamped; a widget that cannot be drawn is dropped with a warning. */
    fun decode(text: String): Result {
        if (text.length > DashboardLimits.MAX_JSON) return Result(null, emptyList(), "too large")
        val root = try { JsonLite.parse(text) } catch (e: JsonError) { return Result(null, emptyList(), "not valid JSON (${e.message})") }
        val o = root as? Map<*, *> ?: return Result(null, emptyList(), "not a dashboard")
        if (o["schema"] != "vs-dashboard") return Result(null, emptyList(), "not a dashboard")
        val ver = (o["version"] as? Double)?.toInt() ?: return Result(null, emptyList(), "missing version")
        if (ver > DashboardLimits.VERSION) return Result(null, emptyList(), "made by a newer app (format $ver)")
        val warnings = ArrayList<String>()
        val id = clean(o["id"] as? String, 40).ifEmpty { "d_" + Integer.toHexString(text.hashCode()) }
        val name = clean(o["name"] as? String, DashboardLimits.MAX_NAME).ifEmpty { "Dashboard" }
        val raw = o["widgets"] as? List<*> ?: return Result(null, emptyList(), "no widgets list")
        val out = ArrayList<Widget>(); val ids = HashSet<String>()
        for ((i, rw) in raw.withIndex()) {
            if (out.size >= DashboardLimits.MAX_WIDGETS) { warnings += "more than ${DashboardLimits.MAX_WIDGETS} widgets: the rest were dropped"; break }
            val m = rw as? Map<*, *> ?: run { warnings += "widget $i is not an object"; null } ?: continue
            val type = (m["type"] as? String)?.let { t -> WType.values().firstOrNull { it.name == t } } ?: run { warnings += "widget $i has an unknown type"; null } ?: continue
            fun f(k: String, d: Float) = (m[k] as? Double)?.toFloat()?.takeIf { !it.isNaN() && !it.isInfinite() } ?: d
            val r = DashboardGeometry.clampRect(f("x", 0f), f("y", 0f), f("w", 0.2f), f("h", 0.2f))
            var wid = clean(m["id"] as? String, 40).ifEmpty { "w$i" }
            while (!ids.add(wid)) wid += "_"
            out += Widget(wid, type, clean(m["field"] as? String, 24), clean(m["label"] as? String, DashboardLimits.MAX_LABEL),
                r[0], r[1], r[2], r[3], m["showLabel"] as? Boolean ?: true, f("font", 1f).coerceIn(0.5f, 3f),
                f("min", 0f), f("max", 0f), clean(m["unit"] as? String, 6), f("decimals", 0f).toInt().coerceIn(0, 3),
                m["bg"] as? Boolean ?: true, m["border"] as? Boolean ?: true,
                (m["warnAbove"] as? Double)?.toFloat()?.takeIf { it.isFinite() }, (m["warnBelow"] as? Double)?.toFloat()?.takeIf { it.isFinite() })
        }
        return Result(Dashboard(id, name, out, ver), warnings)
    }

    private fun clean(s: String?, max: Int) = (s ?: "").filter { it >= ' ' }.trim().take(max)
}
