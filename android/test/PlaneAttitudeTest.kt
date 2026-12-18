// Runs on the PC without Android: feeds known movements to the plane math and compares with the old wheel formula.
// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\PlaneAttitude.kt android\test\PlaneAttitudeTest.kt
//   -include-runtime -d plane.jar && java -jar plane.jar
import com.virtualsteering.PlaneAttitude
import kotlin.math.*

typealias M = DoubleArray
fun mul(a: M, b: M) = M(9) { i -> (0..2).sumOf { a[i / 3 * 3 + it] * b[it * 3 + i % 3] } }
fun rx(d: Double): M { val c = cos(Math.toRadians(d)); val s = sin(Math.toRadians(d)); return doubleArrayOf(1.0, 0.0, 0.0, 0.0, c, -s, 0.0, s, c) }
fun ry(d: Double): M { val c = cos(Math.toRadians(d)); val s = sin(Math.toRadians(d)); return doubleArrayOf(c, 0.0, s, 0.0, 1.0, 0.0, -s, 0.0, c) }
fun rz(d: Double): M { val c = cos(Math.toRadians(d)); val s = sin(Math.toRadians(d)); return doubleArrayOf(c, -s, 0.0, s, c, 0.0, 0.0, 0.0, 1.0) }

/** Phone held with the top leaning [lean] degrees back from upright, the user facing north. */
fun held(lean: Double) = mul(doubleArrayOf(1.0, 0.0, 0.0, 0.0, 0.0, -1.0, 0.0, 1.0, 0.0), rx(-lean))
fun oldBank(m: M) = Math.toDegrees(atan2(-m[6], m[7]))
fun oldPitch(m: M) = Math.toDegrees(atan2(m[8], hypot(m[6], m[7])))

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }

/** Moves from the neutral hold to the end in 1 second and returns (bank, pitch), new and old. */
fun run(lean: Double, end: (Double) -> M): DoubleArray {
    val a = PlaneAttitude(); val start = held(lean)
    for (i in 0..100) a.update(start, 0.005)
    for (i in 1..200) a.update(end(i / 200.0), 0.005)
    val e = end(1.0)
    return doubleArrayOf(a.bankDeg.toDouble(), a.pitchDeg.toDouble(), oldBank(e) - oldBank(start), oldPitch(e) - oldPitch(start))
}

fun main() {
    println("lean  movement               new bank/pitch     old bank/pitch")
    fun show(lean: Double, name: String, r: DoubleArray) = println("%3.0f   %-22s %6.1f %6.1f      %6.1f %6.1f".format(lean, name, r[0], r[1], r[2], r[3]))
    for (lean in listOf(0.0, 30.0, 50.0, 65.0)) {
        val h = held(lean)
        // clockwise = negative turn around the axis pointing at the user
        val wheel = run(lean) { t -> mul(h, rz(-30 * t)) }; show(lean, "turn like a wheel 30", wheel)
        val dip = run(lean) { t -> mul(ry(30 * t), h) }; show(lean, "dip right side 30", dip)   // around the forward axis
        val push = run(lean) { t -> mul(h, rx(-20 * t)) }; show(lean, "push forward 20", push)
        val both = run(lean) { t -> mul(mul(h, rx(-15 * t)), rz(-25 * t)) }; show(lean, "push 15 + turn 25", both)
        check(wheel[0] > 14 && dip[0] > 25, "bank goes right at lean $lean")
        check(abs(wheel[1]) < 3 && abs(dip[1]) < 3, "bank leaks into pitch at lean $lean: ${wheel[1]} ${dip[1]}")
        check(abs(push[1] - 20) < 0.5 && abs(push[0]) < 0.5, "push at lean $lean")
        // Nearly flat (65 + 15 degrees back), turning the phone like a wheel barely tilts it: nothing to measure there.
        if (lean <= 50) check(both[0] > 0.55 * wheel[0], "bank fades while pushing at lean $lean: ${both[0]}")
        check(abs(both[1] - 15) < 4, "combined at lean $lean: ${both[1]}")
        // turning around on a chair must not steer
        val chair = run(lean) { t -> mul(rz(60 * t), h) }
        check(abs(chair[0]) < 0.5 && abs(chair[1]) < 1.5, "chair at lean $lean: ${chair[0]} ${chair[1]}")
    }
    // smooth all the way: no step bigger than the movement itself, also when the phone goes past flat
    val a = PlaneAttitude(); val h = held(60.0); a.update(h, 0.005)
    var last = 0f; var jump = 0f
    for (i in 0..1000) { a.update(mul(mul(h, rx(-45.0 * i / 1000)), rz(-5.0)), 0.005); if (i > 1) jump = max(jump, abs(a.bankDeg - last)); last = a.bankDeg }
    println("largest bank step while tipping past flat: %.2f deg".format(jump)); check(jump < 0.1f, "jump past flat")
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED")
    if (failed > 0) kotlin.system.exitProcess(1)
}
