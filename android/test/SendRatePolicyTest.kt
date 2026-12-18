// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\SendRatePolicy.kt android\test\SendRatePolicyTest.kt -include-runtime -d rate.jar && java -jar rate.jar
import com.virtualsteering.SendRatePolicy

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }
const val S = 1_000_000_000L

fun main() {
    // a brief spike never lowers the rate
    run { val p = SendRatePolicy(); var t = 0L; repeat(30) { p.update(t, 20f, 30); t += S / 10 }; repeat(5) { p.update(t, 200f, 150); t += S / 10 }; repeat(30) { p.update(t, 20f, 30); t += S / 10 }; check(!p.weak, "short spike ignored") }
    // a sustained bad tail does, after 1 s, and not before
    run { val p = SendRatePolicy(); var t = 0L; p.update(t, 20f, 120); t += S / 2; check(!p.update(t, 20f, 120), "not yet at 0.5 s"); t += S; check(p.update(t, 20f, 120), "weak after 1 s") }
    // going back needs 5 s below 50 ms, and a relapse restarts the wait
    run {
        val p = SendRatePolicy(); var t = 0L; p.update(t, 0f, 120); t += 2 * S; p.update(t, 0f, 120); check(p.weak, "weak")
        p.update(t, 0f, 30); t += 4 * S; check(p.update(t, 0f, 30), "still weak at 4 s")
        t += S / 2; p.update(t, 0f, 70); t += 2 * S; check(p.update(t, 0f, 30) , "a relapse (70 ms is above the exit level) restarted the wait")
        t += 5 * S + 1; check(!p.update(t, 0f, 30), "strong again after 5 s of good")
    }
    // hysteresis band: between 50 and 80 ms nothing changes in either direction
    run { val p = SendRatePolicy(); var t = 0L; repeat(100) { p.update(t, 0f, 65); t += S / 10 }; check(!p.weak, "65 ms from strong stays strong"); val q = SendRatePolicy(); q.update(0, 0f, 120); q.update(2 * S, 0f, 120); var u = 2 * S; repeat(100) { q.update(u, 0f, 65); u += S / 10 }; check(q.weak, "65 ms from weak stays weak") }
    // falls back to the ping when no percentile is known; unknown keeps the rate
    run { val p = SendRatePolicy(); p.update(0, 200f, null); check(p.update(S + 1, 200f, null), "ping fallback"); check(p.update(2 * S, -1f, null), "unknown keeps the current rate") }
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED"); if (failed != 0) System.exit(1)
}
