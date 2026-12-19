package com.virtualsteering

/** Starting points for new dashboards. They are ordinary editable dashboards, never locked. */
object DashboardTemplates {
    class Template(val id: String, val title: String, val description: String, val build: () -> List<Widget>)

    private var n = 0
    private fun id() = "w${++n}"
    private fun dig(field: String, label: String, x: Float, y: Float, w: Float, h: Float, unit: String = "", decimals: Int = 0, font: Float = 1f) =
        Widget(id(), WType.DIGITAL, field, label, x, y, w, h, unit = unit, decimals = decimals, fontScale = font)
    private fun gauge(field: String, label: String, x: Float, y: Float, w: Float, h: Float, max: Float, unit: String = "") =
        Widget(id(), WType.GAUGE, field, label, x, y, w, h, max = max, unit = unit)
    private fun bar(field: String, label: String, x: Float, y: Float, w: Float, h: Float) = Widget(id(), WType.BAR, field, label, x, y, w, h)
    private fun shift(x: Float, y: Float, w: Float, h: Float) = Widget(id(), WType.SHIFT, "rpm", "", x, y, w, h, showLabel = false, background = false, border = false)
    private fun gear(x: Float, y: Float, w: Float, h: Float) = Widget(id(), WType.GEAR, "gear", "GEAR", x, y, w, h)
    private fun light(field: String, label: String, x: Float, y: Float, w: Float, h: Float) = Widget(id(), WType.INDICATOR, field, label, x, y, w, h)

    val all: List<Template> = listOf(
        Template("racing", "Racing", "Speed and RPM gauges, gear, pedals, laps") { listOf(
            shift(0.2f, 0.03f, 0.6f, 0.06f), gauge("speed", "SPEED", 0.05f, 0.12f, 0.36f, 0.6f, 300f), gauge("rpm", "RPM", 0.59f, 0.12f, 0.36f, 0.6f, 9000f),
            gear(0.42f, 0.2f, 0.16f, 0.3f), bar("throttle", "THROTTLE", 0.05f, 0.76f, 0.27f, 0.08f), bar("brake", "BRAKE", 0.05f, 0.87f, 0.27f, 0.08f),
            dig("lapTime", "LAP", 0.36f, 0.76f, 0.28f, 0.19f), dig("bestLap", "BEST", 0.68f, 0.76f, 0.27f, 0.19f)) },
        Template("minimal", "Minimal racing", "Just speed, gear and shift lights") { listOf(
            shift(0.15f, 0.05f, 0.7f, 0.08f), dig("speed", "SPEED", 0.1f, 0.2f, 0.55f, 0.6f, "kmh", 0, 2f), gear(0.68f, 0.2f, 0.22f, 0.6f)) },
        Template("detailed", "Detailed racing", "Everything a car reports") { listOf(
            shift(0.2f, 0.02f, 0.6f, 0.05f), gauge("speed", "SPEED", 0.03f, 0.1f, 0.3f, 0.45f, 300f), gauge("rpm", "RPM", 0.67f, 0.1f, 0.3f, 0.45f, 9000f), gear(0.4f, 0.12f, 0.2f, 0.3f),
            dig("fuelPct", "FUEL", 0.03f, 0.58f, 0.15f, 0.16f), dig("engineTemp", "WATER", 0.2f, 0.58f, 0.15f, 0.16f), dig("oilTemp", "OIL", 0.37f, 0.58f, 0.15f, 0.16f),
            dig("tyreFL", "FL", 0.54f, 0.58f, 0.1f, 0.16f), dig("tyreFR", "FR", 0.65f, 0.58f, 0.1f, 0.16f), dig("tyreRL", "RL", 0.76f, 0.58f, 0.1f, 0.16f), dig("tyreRR", "RR", 0.87f, 0.58f, 0.1f, 0.16f),
            bar("throttle", "THROTTLE", 0.03f, 0.78f, 0.25f, 0.07f), bar("brake", "BRAKE", 0.03f, 0.88f, 0.25f, 0.07f),
            dig("lapTime", "LAP", 0.32f, 0.78f, 0.2f, 0.17f), dig("lastLap", "LAST", 0.54f, 0.78f, 0.2f, 0.17f), dig("bestLap", "BEST", 0.76f, 0.78f, 0.2f, 0.17f),
            light("abs", "ABS", 0.88f, 0.4f, 0.09f, 0.1f), light("tc", "TC", 0.88f, 0.28f, 0.09f, 0.1f)) },
        Template("drift", "Drift", "Speed, steering position, throttle and RPM") { listOf(
            shift(0.15f, 0.03f, 0.7f, 0.07f), dig("speed", "SPEED", 0.06f, 0.15f, 0.3f, 0.35f, "kmh", 0, 1.5f), gear(0.4f, 0.15f, 0.2f, 0.35f), gauge("rpm", "RPM", 0.64f, 0.12f, 0.32f, 0.5f, 9000f),
            bar("steer", "STEERING", 0.06f, 0.58f, 0.88f, 0.08f), bar("throttle", "THROTTLE", 0.06f, 0.72f, 0.88f, 0.08f), bar("brake", "BRAKE", 0.06f, 0.86f, 0.88f, 0.08f)) },
        Template("truck", "Truck simulator", "Speed, RPM, fuel and temperatures") { listOf(
            gauge("speed", "SPEED", 0.05f, 0.08f, 0.4f, 0.65f, 130f), gauge("rpm", "RPM", 0.55f, 0.08f, 0.4f, 0.65f, 2500f), gear(0.42f, 0.25f, 0.16f, 0.3f),
            dig("fuelPct", "FUEL", 0.05f, 0.78f, 0.28f, 0.17f), dig("engineTemp", "WATER", 0.36f, 0.78f, 0.28f, 0.17f), dig("oilTemp", "OIL", 0.67f, 0.78f, 0.28f, 0.17f)) },
        Template("flight", "Flight simulator", "Airspeed, altitude, vertical speed, heading (Microsoft Flight Simulator)") { listOf(
            gauge("airspeed", "AIRSPEED", 0.05f, 0.08f, 0.3f, 0.5f, 400f), dig("altitude", "ALTITUDE", 0.38f, 0.1f, 0.24f, 0.22f), dig("vsi", "VERT SPEED", 0.38f, 0.36f, 0.24f, 0.22f),
            dig("heading", "HEADING", 0.67f, 0.1f, 0.28f, 0.22f), dig("gforce", "G", 0.67f, 0.36f, 0.28f, 0.22f), light("gear_down", "GEAR", 0.05f, 0.65f, 0.15f, 0.15f)) },
        Template("aircraft_min", "Minimal aircraft", "Airspeed and altitude only (Microsoft Flight Simulator)") { listOf(
            dig("airspeed", "AIRSPEED", 0.08f, 0.2f, 0.4f, 0.55f, "kmh", 0, 1.6f), dig("altitude", "ALTITUDE", 0.52f, 0.2f, 0.4f, 0.55f, "", 0, 1.6f)) },
        Template("blank", "Blank", "An empty dashboard") { emptyList() },
    )

    fun get(id: String) = all.firstOrNull { it.id == id }
    fun build(templateId: String, dashboardId: String, name: String): Dashboard {
        n = 0
        return Dashboard(dashboardId, name, (get(templateId) ?: get("blank")!!).build())
    }
}
