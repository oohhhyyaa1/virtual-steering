package com.virtualsteering

/** Game data from the PC (SPEC-v2 §2.3). A field is only meaningful when its bit in [valid] is set. */
class Telemetry(
    val valid: Int, val gameId: Int, val sessionState: Int, val speedMps: Float, val rpm: Float, val maxRpm: Float, val gear: Int,
    val fuel: Float, val fuelCap: Float, val engineTemp: Float, val oilTemp: Float, val tyres: FloatArray,
    val lap: Int, val lapMs: Long, val lastLapMs: Long, val bestLapMs: Long, val position: Int, val flags: Int,
    val throttle: Float, val brake: Float, val steer: Float,
) {
    fun has(bit: Int) = valid and bit != 0
    companion object {
        const val SPEED = 1 shl 0; const val RPM = 1 shl 1; const val MAX_RPM = 1 shl 2; const val GEAR = 1 shl 3
        const val FUEL = 1 shl 4; const val FUEL_CAP = 1 shl 5; const val ENGINE_TEMP = 1 shl 6; const val OIL_TEMP = 1 shl 7
        const val TYRES = 1 shl 8; const val LAP = 1 shl 9; const val LAP_TIME = 1 shl 10; const val LAST_LAP = 1 shl 11
        const val BEST_LAP = 1 shl 12; const val POSITION = 1 shl 13; const val FLAGS = 1 shl 14; const val INPUTS = 1 shl 15
        const val FLAG_ABS = 1; const val FLAG_TC = 2; const val FLAG_PIT = 4; const val FLAG_OFFTRACK = 8

        fun read(r: V2.Reader): Telemetry? {
            val valid = r.u32(); r.u32()
            val t = Telemetry(valid, r.u8(), r.u8(), r.f32(), r.f32(), r.f32(), r.i8(), r.f32(), r.f32(), r.f32(), r.f32(),
                floatArrayOf(r.f32(), r.f32(), r.f32(), r.f32()), r.u16(), r.u32().toLong() and 0xFFFFFFFFL,
                r.u32().toLong() and 0xFFFFFFFFL, r.u32().toLong() and 0xFFFFFFFFL, r.u8(), r.u8(), r.f32(), r.f32(), r.f32())
            return if (r.ok) t else null
        }
    }
}
