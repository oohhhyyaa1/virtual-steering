// Runs on the PC without Android: known orientations in, known angles out; filters at different sample rates.
// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\TiltMath.kt android\test\TiltMathTest.kt -include-runtime -d tilt.jar && java -jar tilt.jar
import com.virtualsteering.OneEuro
import com.virtualsteering.TimeLowPass
import com.virtualsteering.TiltMath
import kotlin.math.*

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }
fun near(a: Double, b: Double, tol: Double) = abs(a - b) <= tol

/** Phone coordinates of "up" for a wanted screen-space up vector, per landscape rotation (inverse of TiltMath.screenX/Y). */
fun phoneG(sx: Double, sy: Double, rot: Int): Pair<Float, Float> = when (rot) {
    1 -> sy.toFloat() to (-sx).toFloat()
    2 -> (-sx).toFloat() to (-sy).toFloat()
    3 -> (-sy).toFloat() to sx.toFloat()
    else -> sx.toFloat() to sy.toFloat()
}

fun main() {
    // Wheel angle must read the same turn in every landscape rotation: clockwise = +.
    for (rot in 0..3) for (deg in listOf(-170.0, -90.0, -30.0, 0.0, 10.0, 45.0, 90.0, 135.0)) {
        val r = Math.toRadians(deg)
        val (g0, g1) = phoneG(-sin(r), cos(r), rot)   // turning clockwise moves "up" toward screen-left
        val got = TiltMath.wheelDeg(TiltMath.screenX(g0, g1, rot), TiltMath.screenY(g0, g1, rot)).toDouble()
        check(near(got, deg, 0.01), "wheel rot=$rot want=$deg got=$got")
    }
    // The two landscape directions read the same hold 180 degrees apart: why Tilt must recenter when the display flips.
    run {
        val g0 = 0.3f; val g1 = 0.9f
        val a = TiltMath.wheelDeg(TiltMath.screenX(g0, g1, 1), TiltMath.screenY(g0, g1, 1))
        val b = TiltMath.wheelDeg(TiltMath.screenX(g0, g1, 3), TiltMath.screenY(g0, g1, 3))
        check(near(abs(TiltMath.wrap(a - b)).toDouble(), 180.0, 0.01), "flip is 180 degrees (got ${abs(TiltMath.wrap(a - b))})")
    }
    // Pitch: screen facing up = +90, upright = 0, toward the user = negative.
    check(near(TiltMath.pitchDeg(0f, 0f, 1f).toDouble(), 90.0, 0.01), "pitch flat")
    check(near(TiltMath.pitchDeg(0f, 1f, 0f).toDouble(), 0.0, 0.01), "pitch upright")
    check(TiltMath.pitchDeg(0f, 0.8f, -0.6f) < -30f, "pitch toward user is negative")
    check(near(TiltMath.wrap(190f).toDouble(), -170.0, 1e-4) && near(TiltMath.wrap(-190f).toDouble(), 170.0, 1e-4), "wrap")

    // Accelerometer low-pass: the same time constant at 50 Hz and 200 Hz.
    fun lowpassAt(hz: Int, seconds: Double): Double {
        val f = TimeLowPass(0.08); var y = 0f
        val dtN = 1_000_000_000L / hz
        var t = 0L
        y = f.step(y, 0f, t)
        for (i in 1..(seconds * hz).toInt()) { t += dtN; y = f.step(y, 1f, t) }
        return y.toDouble()
    }
    val lp50 = lowpassAt(50, 0.2); val lp200 = lowpassAt(200, 0.2)
    check(near(lp50, lp200, 0.01), "low-pass rate independent: 50Hz=$lp50 200Hz=$lp200")
    check(near(lp200, 1 - exp(-0.2 / 0.08), 0.01), "low-pass matches 1-exp(-t/tau): $lp200")

    // One-Euro: same input signal sampled at 60, 120 and 400 Hz gives the same output (within a degree).
    fun euro(hz: Int, signal: (Double) -> Double, seconds: Double, min: Double = 1.0): Double {
        val f = OneEuro(min, 0.04)
        val dtN = 1_000_000_000L / hz; var t = 0L; var out = 0.0
        for (i in 0..(seconds * hz).toInt()) { out = f.filter(signal(t / 1e9), t); t += dtN }
        return out
    }
    val sine = { t: Double -> 20 * sin(2 * PI * 0.5 * t) }
    val e60 = euro(60, sine, 3.0); val e120 = euro(120, sine, 3.0); val e400 = euro(400, sine, 3.0)
    check(near(e60, e400, 1.0) && near(e120, e400, 1.0), "one-euro rate independent: $e60 $e120 $e400")
    // A step is followed quickly: >90% after half a second, no overshoot.
    val step = { t: Double -> if (t < 0.5) 0.0 else 20.0 }
    val after = euro(200, step, 1.0, 1.0)
    check(after > 18.0 && after <= 20.0, "step response after 0.5s: $after")
    // Standing still: hand jitter of +-0.3 degrees is smoothed to far less.
    var worst = 0.0; run {
        val f = OneEuro(0.4, 0.04); val rnd = java.util.Random(1); var t = 0L
        for (i in 0..800) { val o = f.filter(rnd.nextGaussian() * 0.3, t); if (i > 200) worst = max(worst, abs(o)); t += 5_000_000L }
    }
    check(worst < 0.25, "jitter smoothed: worst $worst")
    // Angles across +-180 stay on the short way round.
    run {
        val f = OneEuro(1.0, 0.04); var t = 0L; var out = 0.0
        for (i in 0..100) { out = f.filterAngle(if (i % 2 == 0) 179.0 else -179.0, t); t += 5_000_000L }
        check(abs(out) > 170.0, "angle wrap smoothing: $out")
    }
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED")
    if (failed != 0) System.exit(1)
}
