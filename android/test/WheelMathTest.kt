// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\WheelMath.kt android\test\WheelMathTest.kt -include-runtime -d wheel.jar && java -jar wheel.jar
import com.virtualsteering.WheelMath
import kotlin.math.*

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }
fun at(deg: Double, r: Float = 100f) = Pair((cos(Math.toRadians(deg)) * r).toFloat(), (sin(Math.toRadians(deg)) * r).toFloat())

fun main() {
    // slot centers: east = 0, down (screen y grows downward) = 2, west = 4, up = 6
    for (k in 0 until 8) { val (x, y) = at(k * 45.0); check(WheelMath.slot(x, y, 20f) == k, "center of slot $k") }
    // slots are 45 degrees wide: 20 degrees off center is still inside, 25 is the next slot
    run { val (x, y) = at(20.0); check(WheelMath.slot(x, y, 20f) == 0, "20 deg") }
    run { val (x, y) = at(25.0); check(WheelMath.slot(x, y, 20f) == 1, "25 deg") }
    run { val (x, y) = at(-20.0); check(WheelMath.slot(x, y, 20f) == 0, "-20 deg wraps to slot 0") }
    run { val (x, y) = at(-25.0); check(WheelMath.slot(x, y, 20f) == 7, "-25 deg wraps to slot 7") }
    // inside the dead radius there is no selection
    check(WheelMath.slot(5f, 5f, 20f) == -1 && WheelMath.slot(0f, 0f, 20f) == -1, "dead radius")
    // hysteresis: wobbling +-3 degrees around the 22.5 border never changes the slot once chosen
    run {
        var s = WheelMath.slot(at(10.0).first, at(10.0).second, 20f); var changes = 0
        for (i in 0 until 200) { val a = 22.5 + (if (i % 2 == 0) 3.0 else -3.0); val (x, y) = at(a); val n = WheelMath.slot(x, y, 20f, s); if (n != s) changes++; s = n }
        check(changes == 0 && s == 0, "no flicker on the border: $changes changes")
    }
    // a decisive move still changes it
    run { val (x, y) = at(40.0); check(WheelMath.slot(x, y, 20f, 0) == 1, "moving on changes slot") }
    run { val (x, y) = at(180.0 + 5); check(WheelMath.slot(x, y, 20f, 0) == 4, "opposite side changes slot") }
    // sweeping a full circle visits every slot exactly once, in order
    run {
        var s = -1; val seen = ArrayList<Int>()
        for (d in 0..360 step 3) { val (x, y) = at(d.toDouble()); val n = WheelMath.slot(x, y, 20f, s); if (n != s) { seen += n; s = n } }
        check(seen == listOf(0, 1, 2, 3, 4, 5, 6, 7, 0), "sweep order $seen")
    }
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED"); if (failed != 0) System.exit(1)
}
