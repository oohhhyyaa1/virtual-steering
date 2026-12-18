// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\LoopProbe.kt android\test\LoopProbeTest.kt -include-runtime -d loop.jar && java -jar loop.jar
import com.virtualsteering.LoopProbe

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }

fun main() {
    // 2.5 s of a perfectly steady 120 Hz loop that works for 50 microseconds per pass.
    run {
        val p = LoopProbe(); var t = 1_000_000_000L; val period = 8_333_333L
        repeat(300) { p.begin(t); p.end(t + 50_000); t += period }
        val s = p.stats()
        check(s.hz in 118f..122f, "hz ${s.hz}")
        check(s.periodP99Ms in 8.2f..8.5f && s.periodMaxMs < 8.5f, "steady period ${s.periodP99Ms}/${s.periodMaxMs}")
        check(s.workMeanMs in 0.04f..0.06f, "work ${s.workMeanMs}")
    }
    // One 40 ms stall in a second of 8 ms passes shows up as the max but not in the 99th percentile mean work.
    run {
        val p = LoopProbe(); var t = 5_000_000_000L
        repeat(130) { i -> p.begin(t); p.end(t + 100_000); t += if (i == 60) 40_000_000L else 8_000_000L }
        val s = p.stats()
        check(s.periodMaxMs in 39f..41f, "stall visible: ${s.periodMaxMs}")
        check(s.workMeanMs < 0.2f, "work unaffected: ${s.workMeanMs}")
    }
    // A slow pass is reported as work.
    run {
        val p = LoopProbe(); var t = 1L
        repeat(250) { i -> p.begin(t); p.end(t + (if (i == 10) 6_000_000L else 20_000L)); t += 8_000_000L }
        check(p.stats().workMaxMs in 5.9f..6.1f, "work max ${p.stats().workMaxMs}")
    }
    // Before a full second has passed nothing is published, and a flood of passes never overflows the buffers.
    run {
        val p = LoopProbe(16); var t = 1L
        repeat(500) { p.begin(t); p.end(t + 10); t += 1_000_000L }
        check(p.stats().hz >= 0f, "no crash with a tiny buffer")
        val q = LoopProbe(); q.begin(1); q.end(100); check(q.stats().hz == 0f, "nothing published yet")
    }
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED"); if (failed != 0) System.exit(1)
}
