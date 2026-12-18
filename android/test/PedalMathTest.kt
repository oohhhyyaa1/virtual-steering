// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\PedalMath.kt android\test\PedalMathTest.kt -include-runtime -d pedal.jar && java -jar pedal.jar
import com.virtualsteering.PedalFilter
import kotlin.math.abs

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }

fun main() {
    // The first reading is taken as is (touching the pedal never starts from zero and ramps).
    run { val f = PedalFilter(); check(f.update(0.6f, 0) == 0.6f, "first sample") }
    // A single spike is rejected by the median.
    run {
        val f = PedalFilter(); var t = 0L; var peak = 0f
        for (i in 0 until 60) { val v = if (i == 30) 1f else 0.4f; val o = f.update(v, t); if (i >= 5) peak = maxOf(peak, o); t += 8 }
        check(peak < 0.45f, "spike rejected, peak $peak")
    }
    // Two samples in a row are a real change and do pass.
    run {
        val f = PedalFilter(); var t = 0L; var o = 0f
        for (i in 0 until 80) { o = f.update(if (i < 20) 0.2f else 0.9f, t); t += 8 }
        check(abs(o - 0.9f) < 0.02f, "real change reaches target: $o")
    }
    // Same wall-clock response at 60, 120, 240 Hz touch rates (value 100 ms after a step).
    fun after100ms(hz: Int): Float {
        val f = PedalFilter(hysteresis = 0f); val dtMs = 1000.0 / hz; var t = 0.0; var o = 0f
        for (i in 0 until hz * 2 / 10 + 30) { val tm = Math.round(t); o = f.update(if (tm < 200) 0f else 1f, tm); if (tm >= 300) return o; t += dtMs }
        return o
    }
    val a = after100ms(60); val b = after100ms(120); val c = after100ms(240)
    check(abs(a - b) < 0.06f && abs(c - b) < 0.06f, "rate independent: $a $b $c")
    // Jitter of +-1% around 0.5 gives a perfectly steady output after settling.
    run {
        val f = PedalFilter(); var t = 0L; val seen = HashSet<Float>(); val rnd = java.util.Random(3)
        for (i in 0 until 400) { val o = f.update(0.5f + (rnd.nextFloat() - 0.5f) * 0.02f, t); if (i > 100) seen.add(o); t += 8 }
        check(seen.size <= 3, "steady under jitter, distinct values ${seen.size}")
    }
    // Falling to zero really reaches zero (hysteresis never leaves a residue), and reset starts fresh.
    run {
        val f = PedalFilter(); var t = 0L; var o = 0f
        for (i in 0 until 40) { o = f.update(0.8f, t); t += 8 }
        for (i in 0 until 120) { o = f.update(0f, t); t += 8 }
        check(o == 0f, "returns to zero: $o")
        f.reset(); check(f.update(0.3f, t) == 0.3f, "reset")
    }
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED"); if (failed != 0) System.exit(1)
}
