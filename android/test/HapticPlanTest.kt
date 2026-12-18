// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\HapticPlan.kt android\test\HapticPlanTest.kt -include-runtime -d haptic.jar && java -jar haptic.jar
import com.virtualsteering.HapticPlan
import com.virtualsteering.HapticPlan.Action

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }

/** Feeds frames every [stepMs] for [totalMs] and returns how many times a vibration was started. */
fun starts(pattern: Int, level: Int, totalMs: Long, stepMs: Long = 10, planner: HapticPlan.Planner = HapticPlan.Planner(), from: Long = 0): Int {
    var n = 0; var t = from
    while (t < from + totalMs) { if (planner.next(level, pattern, t) is Action.Start) n++; t += stepMs }
    return n
}

fun main() {
    // A steady frame stream restarts a pattern only when its waveform has run out, never every 100 ms.
    for (p in listOf(HapticPlan.STEADY, HapticPlan.PULSES, HapticPlan.BUZZ, HapticPlan.ROUGH)) {
        val len = HapticPlan.wave(p).lengthMs
        val n = starts(p, 200, 1000)
        val max = (1000 / (len - 25)).toInt() + 2
        check(n <= max && n >= 1000 / (len + 10) - 1, "pattern $p restarts $n times in 1 s (waveform $len ms, max $max)")
    }
    // The old 100 ms re-issue would have restarted a 160 ms ABS train 10 times a second.
    check(starts(HapticPlan.PULSES, 200, 1000) <= 8, "abs train is allowed to finish")
    // One-shots play once per occurrence however long the PC keeps signalling them.
    check(starts(HapticPlan.CLICK, 200, 110) == 1, "click once")
    check(starts(HapticPlan.IMPACT, 255, 250) == 1, "impact once")
    // A new occurrence (signal drops, then returns) plays again.
    run {
        val pl = HapticPlan.Planner(); var n = 0
        for (t in 0L until 100L step 10) if (pl.next(200, HapticPlan.CLICK, t) is Action.Start) n++
        pl.next(0, 0, 100)
        for (t in 110L until 200L step 10) if (pl.next(200, HapticPlan.CLICK, t) is Action.Start) n++
        check(n == 2, "second click plays: $n")
    }
    // A running crash is not cut short by the engine buzz; the buzz starts afterwards.
    run {
        val pl = HapticPlan.Planner()
        check(pl.next(255, HapticPlan.IMPACT, 0) is Action.Start, "impact starts")
        check(pl.next(120, HapticPlan.BUZZ, 50) is Action.None, "buzz waits during impact")
        check(pl.next(120, HapticPlan.BUZZ, 140) is Action.Start, "buzz after impact")
    }
    // Small intensity wobble does not restart; a big change does.
    run {
        val pl = HapticPlan.Planner()
        check(pl.next(150, HapticPlan.BUZZ, 0) is Action.Start, "start")
        check(pl.next(160, HapticPlan.BUZZ, 20) is Action.None, "+10 ignored")
        check(pl.next(230, HapticPlan.BUZZ, 40) is Action.Start, "big change restarts")
    }
    // A different pattern replaces the running one; zero level cancels exactly once.
    run {
        val pl = HapticPlan.Planner()
        pl.next(150, HapticPlan.BUZZ, 0)
        check(pl.next(150, HapticPlan.PULSES, 30) is Action.Start, "pattern change")
        check(pl.next(0, 0, 60) is Action.Cancel && pl.next(0, 0, 70) is Action.None, "cancel once")
    }
    // Unknown pattern numbers (a newer PC) play as steady.
    run { val a = HapticPlan.Planner().next(100, 42, 0); check(a is Action.Start && a.pattern == HapticPlan.STEADY, "unknown pattern is steady") }
    // Waveforms are well formed.
    for (p in 0..5) { val w = HapticPlan.wave(p); check(w.timings.size == w.share.size && w.timings[0] == 0L && w.share.all { it in 0f..1f }, "wave $p shape") }
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED"); if (failed != 0) System.exit(1)
}
