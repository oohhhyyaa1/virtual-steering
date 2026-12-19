package com.virtualsteering

/**
 * The telemetry values a dashboard widget (and later the recorder, analyzer and voice engineer) can show, with their units.
 * A field reads null when the game does not report it: nothing here turns a missing value into zero. Pure Kotlin (tests:
 * android/test/TelemetryFieldsTest.kt).
 */
enum class FieldKind { NUMBER, PERCENT, TIME_MS, GEAR, FLAG }
enum class UnitClass { NONE, SPEED, TEMP }
enum class FieldGroup { DRIVING, FLIGHT }

class TField(
    val id: String, val label: String, val group: FieldGroup, val kind: FieldKind, val unitClass: UnitClass = UnitClass.NONE,
    /** Bits of [Telemetry.valid] that must all be set; 0 = never available (a field whose adapter does not exist yet). */
    val needs: Int, private val reader: ((Telemetry) -> Float)?,
    val defaultMin: Float = 0f, val defaultMax: Float = 100f,
) {
    /** What a simulator adapter must provide for this field to ever show. Null = available today. */
    val availableToday get() = reader != null
    fun read(t: Telemetry): Float? {
        val r = reader ?: return null
        if (needs == 0 || t.valid and needs != needs) return null
        val v = r(t)
        return if (v.isNaN() || v.isInfinite()) null else v
    }
}

object TelemetryFields {
    private val T = Telemetry
    val all: List<TField> = listOf(
        TField("speed", "Speed", FieldGroup.DRIVING, FieldKind.NUMBER, UnitClass.SPEED, T.SPEED, { it.speedMps }, 0f, 300f),
        TField("rpm", "RPM", FieldGroup.DRIVING, FieldKind.NUMBER, UnitClass.NONE, T.RPM, { it.rpm }, 0f, 9000f),
        TField("maxRpm", "RPM limit", FieldGroup.DRIVING, FieldKind.NUMBER, UnitClass.NONE, T.MAX_RPM, { it.maxRpm }, 0f, 9000f),
        TField("gear", "Gear", FieldGroup.DRIVING, FieldKind.GEAR, UnitClass.NONE, T.GEAR, { it.gear.toFloat() }, -1f, 8f),
        TField("fuel", "Fuel", FieldGroup.DRIVING, FieldKind.NUMBER, UnitClass.NONE, T.FUEL, { it.fuel }, 0f, 100f),
        TField("fuelPct", "Fuel level", FieldGroup.DRIVING, FieldKind.PERCENT, UnitClass.NONE, T.FUEL or T.FUEL_CAP,
            { if (it.fuelCap > 0f) it.fuel / it.fuelCap else Float.NaN }, 0f, 1f),
        TField("engineTemp", "Engine / water temp", FieldGroup.DRIVING, FieldKind.NUMBER, UnitClass.TEMP, T.ENGINE_TEMP, { it.engineTemp }, 40f, 140f),
        TField("oilTemp", "Oil temp", FieldGroup.DRIVING, FieldKind.NUMBER, UnitClass.TEMP, T.OIL_TEMP, { it.oilTemp }, 40f, 160f),
        TField("tyreFL", "Tyre temp front left", FieldGroup.DRIVING, FieldKind.NUMBER, UnitClass.TEMP, T.TYRES, { it.tyres[0] }, 20f, 140f),
        TField("tyreFR", "Tyre temp front right", FieldGroup.DRIVING, FieldKind.NUMBER, UnitClass.TEMP, T.TYRES, { it.tyres[1] }, 20f, 140f),
        TField("tyreRL", "Tyre temp rear left", FieldGroup.DRIVING, FieldKind.NUMBER, UnitClass.TEMP, T.TYRES, { it.tyres[2] }, 20f, 140f),
        TField("tyreRR", "Tyre temp rear right", FieldGroup.DRIVING, FieldKind.NUMBER, UnitClass.TEMP, T.TYRES, { it.tyres[3] }, 20f, 140f),
        TField("lap", "Lap", FieldGroup.DRIVING, FieldKind.NUMBER, UnitClass.NONE, T.LAP, { it.lap.toFloat() }, 0f, 100f),
        TField("lapTime", "Lap time", FieldGroup.DRIVING, FieldKind.TIME_MS, UnitClass.NONE, T.LAP_TIME, { it.lapMs.toFloat() }),
        TField("lastLap", "Previous lap", FieldGroup.DRIVING, FieldKind.TIME_MS, UnitClass.NONE, T.LAST_LAP, { it.lastLapMs.toFloat() }),
        TField("bestLap", "Best lap", FieldGroup.DRIVING, FieldKind.TIME_MS, UnitClass.NONE, T.BEST_LAP, { it.bestLapMs.toFloat() }),
        TField("position", "Position", FieldGroup.DRIVING, FieldKind.NUMBER, UnitClass.NONE, T.POSITION, { if (it.position > 0) it.position.toFloat() else Float.NaN }, 0f, 30f),
        TField("throttle", "Throttle", FieldGroup.DRIVING, FieldKind.PERCENT, UnitClass.NONE, T.INPUTS, { it.throttle }, 0f, 1f),
        TField("brake", "Brake", FieldGroup.DRIVING, FieldKind.PERCENT, UnitClass.NONE, T.INPUTS, { it.brake }, 0f, 1f),
        TField("steer", "Steering", FieldGroup.DRIVING, FieldKind.PERCENT, UnitClass.NONE, T.INPUTS, { it.steer }, -1f, 1f),
        TField("abs", "ABS active", FieldGroup.DRIVING, FieldKind.FLAG, UnitClass.NONE, T.FLAGS, { if (it.flags and T.FLAG_ABS != 0) 1f else 0f }, 0f, 1f),
        TField("tc", "Traction control active", FieldGroup.DRIVING, FieldKind.FLAG, UnitClass.NONE, T.FLAGS, { if (it.flags and T.FLAG_TC != 0) 1f else 0f }, 0f, 1f),
        TField("pit", "Pit limiter", FieldGroup.DRIVING, FieldKind.FLAG, UnitClass.NONE, T.FLAGS, { if (it.flags and T.FLAG_PIT != 0) 1f else 0f }, 0f, 1f),
        TField("offTrack", "Off track", FieldGroup.DRIVING, FieldKind.FLAG, UnitClass.NONE, T.FLAGS, { if (it.flags and T.FLAG_OFFTRACK != 0) 1f else 0f }, 0f, 1f),
        // Flight: filled by the Microsoft Flight Simulator (SimConnect) adapter through the optional flight trailer (SPEC-v2.md 2.18).
        // They read null for a driving game. Altitude is shown in feet and vertical speed in feet per minute (aviation units).
        TField("airspeed", "Airspeed", FieldGroup.FLIGHT, FieldKind.NUMBER, UnitClass.SPEED, T.AIRSPEED, { it.flight?.airspeedMps ?: Float.NaN }, 0f, 400f),
        TField("altitude", "Altitude (ft)", FieldGroup.FLIGHT, FieldKind.NUMBER, UnitClass.NONE, T.ALTITUDE, { (it.flight?.altitudeM ?: Float.NaN) / 0.3048f }, 0f, 40000f),
        TField("vsi", "Vertical speed (ft/min)", FieldGroup.FLIGHT, FieldKind.NUMBER, UnitClass.NONE, T.VSI, { (it.flight?.vsiMps ?: Float.NaN) / 0.00508f }, -3000f, 3000f),
        TField("heading", "Heading", FieldGroup.FLIGHT, FieldKind.NUMBER, UnitClass.NONE, T.HEADING, { it.flight?.headingDeg ?: Float.NaN }, 0f, 360f),
        TField("pitch", "Pitch", FieldGroup.FLIGHT, FieldKind.NUMBER, UnitClass.NONE, T.PITCH, { it.flight?.pitchDeg ?: Float.NaN }, -90f, 90f),
        TField("bank", "Bank", FieldGroup.FLIGHT, FieldKind.NUMBER, UnitClass.NONE, T.BANK, { it.flight?.bankDeg ?: Float.NaN }, -90f, 90f),
        TField("gforce", "G-force", FieldGroup.FLIGHT, FieldKind.NUMBER, UnitClass.NONE, T.GFORCE, { it.flight?.gForce ?: Float.NaN }, -3f, 9f),
        TField("flaps", "Flaps", FieldGroup.FLIGHT, FieldKind.PERCENT, UnitClass.NONE, T.FLAPS, { it.flight?.flaps ?: Float.NaN }, 0f, 1f),
        TField("gear_down", "Landing gear down", FieldGroup.FLIGHT, FieldKind.FLAG, UnitClass.NONE, T.GEAR_DOWN, { it.flight?.let { f -> if (f.gearDown) 1f else 0f } ?: Float.NaN }, 0f, 1f),
    )
    private val byId = all.associateBy { it.id }
    fun get(id: String): TField? = byId[id]

    fun speedUnits() = listOf("kmh", "mph", "mps")
    fun tempUnits() = listOf("c", "f")
    fun unitsFor(f: TField): List<String> = when (f.unitClass) { UnitClass.SPEED -> speedUnits(); UnitClass.TEMP -> tempUnits(); else -> emptyList() }
    fun defaultUnit(f: TField, mph: Boolean = false): String = when (f.unitClass) { UnitClass.SPEED -> if (mph) "mph" else "kmh"; UnitClass.TEMP -> "c"; else -> "" }

    /** Converts a value read in SI-ish units (m/s, degrees C) to [unit]. Unknown units leave the value alone. */
    fun convert(f: TField, v: Float, unit: String): Float = when {
        f.unitClass == UnitClass.SPEED && unit == "kmh" -> v * 3.6f
        f.unitClass == UnitClass.SPEED && unit == "mph" -> v * 2.23694f
        f.unitClass == UnitClass.TEMP && unit == "f" -> v * 9f / 5f + 32f
        else -> v
    }

    fun unitLabel(f: TField, unit: String): String = when {
        f.unitClass == UnitClass.SPEED -> when (unit) { "mph" -> "MPH"; "mps" -> "m/s"; else -> "KM/H" }
        f.unitClass == UnitClass.TEMP -> if (unit == "f") "°F" else "°C"
        f.kind == FieldKind.PERCENT -> "%"
        else -> ""
    }

    /** The text a widget shows for [raw] (the value as read, before unit conversion). */
    fun format(f: TField, raw: Float, unit: String, decimals: Int): String = when (f.kind) {
        FieldKind.TIME_MS -> { val ms = raw.toLong().coerceAtLeast(0); "%d:%02d.%03d".format(ms / 60000, (ms / 1000) % 60, ms % 1000) }
        FieldKind.GEAR -> { val g = raw.toInt(); if (g < 0) "R" else if (g == 0) "N" else g.toString() }
        FieldKind.FLAG -> if (raw >= 0.5f) "ON" else "OFF"
        FieldKind.PERCENT -> "%.${decimals.coerceIn(0, 3)}f".format(raw * 100f)
        FieldKind.NUMBER -> "%.${decimals.coerceIn(0, 3)}f".format(convert(f, raw, unit))
    }
}
