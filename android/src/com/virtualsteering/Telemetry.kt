package com.virtualsteering

/** Game data from the PC (SPEC-v2 §2.3). A field is only meaningful when its bit in [valid] is set. */
class Telemetry(
    val valid: Int, val gameId: Int, val sessionState: Int, val speedMps: Float, val rpm: Float, val maxRpm: Float, val gear: Int,
    val fuel: Float, val fuelCap: Float, val engineTemp: Float, val oilTemp: Float, val tyres: FloatArray,
    val lap: Int, val lapMs: Long, val lastLapMs: Long, val bestLapMs: Long, val position: Int, val flags: Int,
    val throttle: Float, val brake: Float, val steer: Float,
    /** Flight values from the optional trailer (SPEC-v2.md 2.18), or null for a driving game / an older PC. Metric. */
    val flight: Flight? = null,
) {
    /** airspeed m/s, altitude m, vertical speed m/s, heading deg, pitch deg (+ nose up), bank deg (+ right wing down), g, flaps 0..1, gear down. */
    class Flight(val airspeedMps: Float, val altitudeM: Float, val vsiMps: Float, val headingDeg: Float, val pitchDeg: Float,
                 val bankDeg: Float, val gForce: Float, val flaps: Float, val gearDown: Boolean)

    fun has(bit: Int) = valid and bit != 0
    companion object {
        const val SPEED = 1 shl 0; const val RPM = 1 shl 1; const val MAX_RPM = 1 shl 2; const val GEAR = 1 shl 3
        const val FUEL = 1 shl 4; const val FUEL_CAP = 1 shl 5; const val ENGINE_TEMP = 1 shl 6; const val OIL_TEMP = 1 shl 7
        const val TYRES = 1 shl 8; const val LAP = 1 shl 9; const val LAP_TIME = 1 shl 10; const val LAST_LAP = 1 shl 11
        const val BEST_LAP = 1 shl 12; const val POSITION = 1 shl 13; const val FLAGS = 1 shl 14; const val INPUTS = 1 shl 15
        // Flight valid bits live in the same word at bits 19..27 (the wire carries them in the trailer, shifted down by 19).
        const val AIRSPEED = 1 shl 19; const val ALTITUDE = 1 shl 20; const val VSI = 1 shl 21; const val HEADING = 1 shl 22
        const val PITCH = 1 shl 23; const val BANK = 1 shl 24; const val GFORCE = 1 shl 25; const val FLAPS = 1 shl 26; const val GEAR_DOWN = 1 shl 27
        const val FLIGHT_MASK = 0x0FF80000
        const val FLAG_ABS = 1; const val FLAG_TC = 2; const val FLAG_PIT = 4; const val FLAG_OFFTRACK = 8

        fun read(r: V2.Reader): Telemetry? {
            var valid = r.u32() and 0xFFFF; r.u32()                  // the old valid word only ever has bits 0..15
            val base = Telemetry(valid, r.u8(), r.u8(), r.f32(), r.f32(), r.f32(), r.i8(), r.f32(), r.f32(), r.f32(), r.f32(),
                floatArrayOf(r.f32(), r.f32(), r.f32(), r.f32()), r.u16(), r.u32().toLong() and 0xFFFFFFFFL,
                r.u32().toLong() and 0xFFFFFFFFL, r.u32().toLong() and 0xFFFFFFFFL, r.u8(), r.u8(), r.f32(), r.f32(), r.f32())
            if (!r.ok) return null
            // Optional flight trailer: 4 + 8 floats + 1 byte. A short or missing trailer just means "no flight data".
            if (r.left() < 4 + 8 * 4 + 1) return base
            val bits = (r.u32() and 0x1FF) shl 19
            val fl = Flight(r.f32(), r.f32(), r.f32(), r.f32(), r.f32(), r.f32(), r.f32(), r.f32(), r.u8() != 0)
            if (!r.ok) return base
            return Telemetry(valid or bits, base.gameId, base.sessionState, base.speedMps, base.rpm, base.maxRpm, base.gear, base.fuel, base.fuelCap,
                base.engineTemp, base.oilTemp, base.tyres, base.lap, base.lapMs, base.lastLapMs, base.bestLapMs, base.position, base.flags,
                base.throttle, base.brake, base.steer, fl)
        }
    }
}
