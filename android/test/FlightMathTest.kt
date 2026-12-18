// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\FlightMath.kt android\test\FlightMathTest.kt -include-runtime -d flight.jar && java -jar flight.jar
import com.virtualsteering.FlightMath
import kotlin.math.abs

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }

fun main() {
    for (type in 0..2) for (expo in listOf(0f, 0.3f, 1f)) for (dz in listOf(0f, 0.05f, 0.2f)) {
        val tag = "type=$type expo=$expo dz=$dz"
        check(FlightMath.shape(0f, dz, expo, type) == 0f, "center $tag")
        check(abs(FlightMath.shape(1f, dz, expo, type) - 1f) < 1e-6f, "full deflection $tag")
        check(FlightMath.shape(dz * 0.99f, dz, expo, type) == 0f, "inside dead zone $tag")
        var prev = 0f; var mono = true
        for (i in 0..100) { val y = FlightMath.shape(i / 100f, dz, expo, type); if (y < prev - 1e-6f) mono = false; prev = y }
        check(mono, "monotonic $tag")
        for (x in listOf(0.1f, 0.4f, 0.9f)) check(FlightMath.shape(-x, dz, expo, type) == -FlightMath.shape(x, dz, expo, type), "symmetric $tag x=$x")
    }
    check(abs(FlightMath.shape(0.5f, 0f, 0f, 1) - 0.5f) < 1e-6f, "linear")
    check(FlightMath.shape(0.5f, 0f, 0.5f, 0) < 0.5f, "expo is softer at the center")
    check(FlightMath.shape(0.5f, 0f, 0.5f, 2) > 0.5f, "aggressive is quicker off center")
    // Axes do not affect each other: shaping roll with one dead zone and pitch with another is just two calls.
    check(FlightMath.shape(0.1f, 0.15f, 0.2f, 0) == 0f && FlightMath.shape(0.1f, 0f, 0.2f, 0) > 0f, "independent dead zones")
    // Rudder
    check(FlightMath.rudder(0.5f, 1f, 0f) == 0.5f, "rudder unchanged by default")
    check(abs(FlightMath.rudder(0.5f, 0.5f, 0f) - 0.25f) < 1e-6f, "rudder sensitivity")
    check(FlightMath.rudder(0.05f, 1f, 0.1f) == 0f && abs(FlightMath.rudder(1f, 1f, 0.1f) - 1f) < 1e-6f, "rudder dead zone")
    check(FlightMath.rudder(-0.5f, 2f, 0f) == -1f, "rudder clamps")
    // Throttle
    check(FlightMath.throttle(0f, 2f) == 0f && abs(FlightMath.throttle(1f, 2f) - 1f) < 1e-6f, "throttle ends")
    check(abs(FlightMath.throttle(0.5f, 1f) - 0.5f) < 1e-6f, "throttle linear by default")
    check(FlightMath.throttle(0.5f, 2f) < 0.5f, "throttle finer at low power")
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED"); if (failed != 0) System.exit(1)
}
