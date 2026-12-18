// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\LatencyStats.kt android\test\LatencyStatsTest.kt -include-runtime -d lat.jar && java -jar lat.jar
import com.virtualsteering.LatencyStats
import com.virtualsteering.LinkQuality

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }

fun main() {
    val s = LatencyStats()
    check(s.percentiles() == null, "empty")
    repeat(10) { s.record(20f) }
    check(s.percentiles() == null, "too few samples")
    // 1..100 ms: median 50, 95th 95, 99th 99
    s.clear(); for (i in 1..100) s.record(i.toFloat())
    val p = s.percentiles()!!
    check(p[0] in 49..51 && p[1] in 94..96 && p[2] in 98..100, "uniform ${p.toList()}")
    // spikes show in p99 but not in the median
    s.clear(); repeat(98) { s.record(15f) }; s.record(300f); s.record(320f)
    val q = s.percentiles()!!
    check(q[0] == 15 && q[2] >= 300, "spike visible in p99: ${q.toList()}")
    // only the last 512 count
    s.clear(); repeat(600) { s.record(500f) }; repeat(512) { s.record(10f) }
    check(s.count == 512 && s.percentiles()!![2] == 10, "old samples dropped")
    // a value above the u16 range is clamped (it is sent as u16, 0xFFFF = unknown)
    s.clear(); repeat(30) { s.record(90_000f) }
    check(s.percentiles()!![0] == 0xFFFE, "clamped")
    // quality words use the tail when known
    check(LinkQuality.label(15f, null) == "good" && LinkQuality.label(50f, null) == "fair" && LinkQuality.label(120f, null) == "poor", "by ping")
    check(LinkQuality.label(15f, 150) == "poor", "a good average with a bad tail is poor")
    check(LinkQuality.label(-1f, null) == "", "unknown")
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED"); if (failed != 0) System.exit(1)
}
