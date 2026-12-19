// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\{V2Wire,Telemetry,TelemetryFields}.kt android\test\FlightTelemetryTest.kt -include-runtime -nowarn -d x.jar
// Flight telemetry on the phone: parses the TELEMETRY payload exactly as the PC writes it (pc/src/net/Session.cpp, encodeTelemetryPayload), with and
// without the optional flight trailer, and turns it into dashboard values. A driving payload must stay byte for byte what older phones read.
import com.virtualsteering.*

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }
fun V2.Writer.f32(v: Float) = u32(java.lang.Float.floatToIntBits(v))

// The fixed 83-byte part, same field order as the PC.
fun fixed(valid: Int): V2.Writer {
    val w = V2.Writer()
    w.u32(valid and 0xFFFF).u32(1234).u8(6).u8(2).f32(40f).f32(5000f).f32(8000f).u8(3)
    w.f32(30f).f32(60f).f32(90f).f32(100f)
    for (i in 0 until 4) w.f32(80f + i)
    w.u16(4).u32(61234).u32(62000).u32(60500).u8(3).u8(0).f32(0.5f).f32(0.25f).f32(-0.1f)
    return w
}
fun flightTrailer(w: V2.Writer, bits: Int, air: Float, alt: Float, vsi: Float, hdg: Float, pitch: Float, bank: Float, g: Float, flaps: Float, gear: Int) {
    w.u32(bits).f32(air).f32(alt).f32(vsi).f32(hdg).f32(pitch).f32(bank).f32(g).f32(flaps).u8(gear)
}
fun parse(b: ByteArray) = Telemetry.read(V2.Reader(b, 0, b.size))

fun main() {
    // a driving payload: exactly 83 bytes, no flight data, nothing reads as flight
    val car = fixed(Telemetry.SPEED or Telemetry.RPM).bytes()
    check(car.size == 83, "driving payload is 83 bytes (is ${car.size})")
    val t = parse(car)
    check(t != null && t.flight == null && t.has(Telemetry.SPEED) && t.valid and Telemetry.FLIGHT_MASK == 0, "driving frame has no flight")
    check(TelemetryFields.get("altitude")!!.read(t!!) == null && TelemetryFields.get("airspeed")!!.read(t) == null, "flight fields read null for a driving game")

    // a flight payload: 83 + 37 bytes
    val w = fixed(Telemetry.RPM or Telemetry.FUEL)
    val bits = (Telemetry.AIRSPEED or Telemetry.ALTITUDE or Telemetry.VSI or Telemetry.HEADING or Telemetry.PITCH or Telemetry.BANK or Telemetry.GFORCE or Telemetry.FLAPS or Telemetry.GEAR_DOWN) ushr 19
    flightTrailer(w, bits, 61.7f, 1524f, 2.54f, 271f, 4.5f, -12f, 1.25f, 0.5f, 1)
    val fb = w.bytes()
    check(fb.size == 83 + 37, "flight payload is 120 bytes (is ${fb.size})")
    val f = parse(fb)!!
    check(f.flight != null && f.valid and Telemetry.FLIGHT_MASK == Telemetry.FLIGHT_MASK && f.has(Telemetry.RPM), "flight bits restored into the valid word")
    check(f.valid and 0xFFFF == (Telemetry.RPM or Telemetry.FUEL), "the old bits are untouched")
    check(f.flight!!.gearDown && f.flight!!.flaps == 0.5f && f.flight!!.headingDeg == 271f && f.flight!!.pitchDeg == 4.5f && f.flight!!.bankDeg == -12f, "values")
    val alt = TelemetryFields.get("altitude")!!.read(f)!!; val vsi = TelemetryFields.get("vsi")!!.read(f)!!
    check(Math.abs(alt - 5000f) < 0.5f, "altitude shown in feet (1524 m = 5000 ft, got $alt)")
    check(Math.abs(vsi - 500f) < 0.5f, "vertical speed shown in feet per minute (2.54 m/s = 500, got $vsi)")
    check(TelemetryFields.get("airspeed")!!.read(f) == 61.7f, "airspeed stays in m/s (the speed unit setting converts it)")
    check(TelemetryFields.get("gear_down")!!.read(f) == 1f && TelemetryFields.get("flaps")!!.read(f) == 0.5f && TelemetryFields.get("bank")!!.read(f) == -12f, "gear, flaps, bank")

    // only some flight values valid: the others read null, not zero
    val w2 = fixed(0); flightTrailer(w2, (Telemetry.ALTITUDE or Telemetry.HEADING) ushr 19, 0f, 1000f, 0f, 90f, 0f, 0f, 0f, 0f, 0)
    val p = parse(w2.bytes())!!
    check(TelemetryFields.get("altitude")!!.read(p) != null && TelemetryFields.get("heading")!!.read(p) == 90f, "reported values show")
    check(TelemetryFields.get("airspeed")!!.read(p) == null && TelemetryFields.get("gear_down")!!.read(p) == null && TelemetryFields.get("gforce")!!.read(p) == null, "unreported values are null, not 0")

    // a damaged trailer never breaks the frame: truncated -> a normal driving frame
    val cut = fb.copyOf(83 + 20)
    val c = parse(cut)
    check(c != null && c.flight == null && c.valid and Telemetry.FLIGHT_MASK == 0, "a truncated trailer is ignored")
    // a truncated fixed part is rejected as before
    check(parse(car.copyOf(60)) == null, "a short payload is rejected")
    // an old PC: the trailer-less frame of a flight game just shows no flight values
    check(parse(fixed(Telemetry.RPM).bytes())!!.flight == null, "no trailer from an older PC")

    if (failed > 0) { println("$failed FAILED"); System.exit(1) }
    println("ALL PASSED")
}
