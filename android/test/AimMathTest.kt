// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\AimMath.kt android\test\AimMathTest.kt -include-runtime -d aim.jar && java -jar aim.jar
import com.virtualsteering.AimMath
import kotlin.math.*

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }

fun main() {
    // The time constants reproduce the old per-call numbers at 120 Hz.
    check(abs(AimMath.alpha(0.008333f, AimMath.FINGER_TAU) - 0.5f) < 0.01f, "finger alpha at 120 Hz")
    check(abs(AimMath.alpha(0.008333f, AimMath.OUTPUT_TAU) - 0.7f) < 0.01f, "output alpha at 120 Hz")
    // Same wall-clock response whatever the tick rate: step to 1.0 and look at 50 ms.
    fun settled(hz: Int): Float { var y = 0f; repeat(hz / 20) { y += AimMath.alpha(1f / hz, AimMath.OUTPUT_TAU) * (1f - y) }; return y }
    check(abs(settled(60) - settled(120)) < 0.01f && abs(settled(240) - settled(120)) < 0.01f, "rate independent: ${settled(60)} ${settled(120)} ${settled(240)}")
    check(AimMath.alpha(0f, AimMath.OUTPUT_TAU) == 0f && AimMath.alpha(-1f, 0.01f) == 0f, "no time, no movement")
    // Curve: dead band below 0.8%, boost floor, monotonic, odd, capped at 1, linear when expo=0 and boost=0.
    check(AimMath.curve(0.005f, 0.2f, 0.12f) == 0f, "dead band")
    check(abs(AimMath.curve(0.01f, 0.2f, 0.12f) - 0.12f) < 0.02f, "boost floor for slow aim")
    var prev = 0f; var mono = true
    for (i in 1..100) { val c = AimMath.curve(i / 100f, 0.3f, 0.1f); if (c < prev) mono = false; prev = c }
    check(mono && abs(prev - 1f) < 1e-6f, "monotonic up to 1")
    check(AimMath.curve(-0.5f, 0.2f, 0.1f) == -AimMath.curve(0.5f, 0.2f, 0.1f), "odd function")
    check(AimMath.curve(3f, 0.2f, 0.1f) == 1f, "capped")
    check(abs(AimMath.curve(0.4f, 0f, 0f) - 0.4f) < 1e-6f, "linear")
    // Applied to the swipe as one vector, a diagonal keeps its direction (the curve scales the length only).
    val nx = 0.3f; val ny = 0.1f; val mag = hypot(nx, ny); val out = AimMath.curve(mag, 0.2f, 0.1f)
    check(abs(atan2(ny / mag * out, nx / mag * out) - atan2(ny, nx)) < 1e-6f, "diagonal direction kept")
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED"); if (failed != 0) System.exit(1)
}
