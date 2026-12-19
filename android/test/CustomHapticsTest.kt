// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\{JsonLite,HapticPlan,CustomHaptics}.kt android\test\CustomHapticsTest.kt -include-runtime -nowarn -d x.jar
import com.virtualsteering.*

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }
fun segs(vararg p: Pair<Int, Int>) = p.map { HapticSegment(it.first, it.second) }

fun main() {
    // built-ins are untouched until something is installed
    val builtIn = HapticPlan.wave(HapticPlan.PULSES)
    check(builtIn.timings.size == 6 && builtIn.lengthMs == 160L, "built-in ABS wave")

    // validation: clamps, and refuses what cannot work
    check(CustomHaptics.validate(emptyList()) == null, "empty is refused")
    check(CustomHaptics.validate(segs(50 to 0, 50 to 0)) == null, "all pauses (nothing to feel) is refused")
    check(CustomHaptics.validate(segs(*Array(25) { 10 to 50 })) == null, "too many segments")
    check(CustomHaptics.validate(segs(2000 to 80, 2000 to 80)) == null, "longer than 3 s")
    val c = CustomHaptics.validate(segs(1 to 150, 99999 to -5, 30 to 40))
    check(c == null || c.all { it.durationMs in 5..2000 && it.amp in 0..100 }, "clamped")
    check(CustomHaptics.validate(segs(1 to 150, 20 to 0))!!.let { it[0].durationMs == 5 && it[0].amp == 100 }, "tiny duration and big amplitude clamp")

    // waveform conversion keeps the off/on alternation (needed by phones without amplitude control) and the total time
    fun alternates(w: HapticPlan.Wave) = w.timings.indices.all { i -> if (i % 2 == 0) w.share[i] == 0f else w.share[i] > 0f || w.timings[i] == 0L }
    for (list in listOf(segs(40 to 100, 30 to 0, 40 to 60), segs(40 to 100, 40 to 50, 40 to 25), segs(30 to 0, 40 to 100), segs(20 to 100, 10 to 0, 10 to 0, 20 to 100), segs(60 to 70))) {
        val p = CustomPattern("p1", "x", CustomHaptics.validate(list)!!); val w = p.toWave()
        check(alternates(w), "alternates for ${list.map { it.durationMs to it.amp }}: ${w.timings.toList()} ${w.share.toList()}")
        check(w.lengthMs == p.lengthMs.toLong(), "total time is kept (${w.lengthMs} vs ${p.lengthMs})")
        check(w.timings[0] == (if (list[0].amp == 0) list[0].durationMs.toLong() else 0L), "starts at once, or after the leading pause")
    }
    // two loud segments in a row keep their own strengths
    run { val w = CustomPattern("p", "x", segs(40 to 100, 40 to 50)).toWave(); check(w.share.toList().filter { it > 0f } == listOf(1f, .5f), "amplitudes kept per segment") }

    // library: add, rename, duplicate, delete, limits
    val h = CustomHaptics()
    val a = h.add("  Sharp  ", segs(30 to 100, 30 to 0, 30 to 100))!!
    check(a.name == "Sharp" && a.id == "p1" && h.patterns.size == 1, "add trims the name")
    check(h.add("bad", emptyList()) == null && h.patterns.size == 1, "an unusable pattern is not added")
    check(h.rename("p1", "Tick") && h.get("p1")!!.name == "Tick" && !h.rename("nope", "x"), "rename")
    val d = h.duplicate("p1")!!; check(d.id == "p2" && d.name == "Tick copy" && d.segments.size == 3, "duplicate")
    check(h.update("p2", "Other", segs(10 to 80)) && h.get("p2")!!.segments.size == 1 && !h.update("p2", "x", emptyList()), "update refuses a bad edit and keeps the old one")
    repeat(40) { h.add("n", segs(10 to 50)) }; check(h.patterns.size == CustomHaptics.MAX_PATTERNS, "library is bounded")

    // assignment: only real events, only existing patterns; deleting returns the event to its built-in
    val g = CustomHaptics(); g.add("A", segs(40 to 100, 40 to 0, 40 to 100)); g.add("B", segs(25 to 60))
    g.assign(HapticPlan.PULSES, "p1"); g.assign(HapticPlan.CLICK, "p2"); g.assign(HapticPlan.STEADY, "p1"); g.assign(HapticPlan.BUZZ, "nope")
    check(g.assignedTo(HapticPlan.PULSES) == "p1" && g.assignedTo(HapticPlan.CLICK) == "p2" && g.assignedTo(HapticPlan.STEADY) == null && g.assignedTo(HapticPlan.BUZZ) == null, "assignments")
    check(g.overrides().keys == setOf(HapticPlan.PULSES, HapticPlan.CLICK), "overrides")
    HapticPlan.install(g.overrides())
    check(HapticPlan.wave(HapticPlan.PULSES).lengthMs == 120L && HapticPlan.wave(HapticPlan.BUZZ).lengthMs == HapticPlan.builtIn(HapticPlan.BUZZ).lengthMs, "installed wave replaces only its event")
    check(HapticPlan.wave(HapticPlan.STEADY).lengthMs == 160L, "the game's own rumble is never replaced")
    // the planner honours the new length and keeps one-shot behaviour tied to the event, not the wave
    run {
        val pl = HapticPlan.Planner()
        check(pl.next(200, HapticPlan.CLICK, 0) is HapticPlan.Action.Start && pl.next(200, HapticPlan.CLICK, 5) is HapticPlan.Action.None, "a custom click is still played once per occurrence")
        val pl2 = HapticPlan.Planner(); pl2.next(200, HapticPlan.PULSES, 0)
        check(pl2.next(200, HapticPlan.PULSES, 60) is HapticPlan.Action.None && pl2.next(200, HapticPlan.PULSES, 110) is HapticPlan.Action.Start, "a 120 ms custom pattern is let finish, then chained")
    }
    g.delete("p1"); check(g.assignedTo(HapticPlan.PULSES) == null && g.overrides().keys == setOf(HapticPlan.CLICK), "deleting a pattern restores the built-in")
    HapticPlan.install(emptyMap()); check(HapticPlan.wave(HapticPlan.PULSES).lengthMs == 160L && HapticPlan.wave(HapticPlan.CLICK).lengthMs == 18L, "uninstall restores everything")

    // JSON round trip, hostile input
    val r = CustomHaptics.fromJson(g.toJson()); check(r.patterns.size == 1 && r.patterns[0].name == "B" && r.assignedTo(HapticPlan.CLICK) == "p2", "round trip")
    check(CustomHaptics.fromJson(null).patterns.isEmpty() && CustomHaptics.fromJson("{{").patterns.isEmpty() && CustomHaptics.fromJson("[1]").patterns.isEmpty(), "garbage is empty")
    val evil = CustomHaptics.fromJson("""{"patterns":[{"id":"p1","name":"ok","segments":[[20,100]]},{"id":"p1","name":"dup","segments":[[20,100]]},{"id":"../x","segments":[[20,100]]},
        {"id":"p3","segments":[[20,0]]},{"id":"p4","segments":[["a",1]]},5,{"id":"p5","name":"${"n".repeat(500)}","segments":[[9999999,100]]}],"assign":{"4":"p1","99":"p1","2":"zzz","x":"p1"}}""")
    check(evil.patterns.map { it.id } == listOf("p1", "p5") && evil.patterns[0].name == "ok", "bad entries skipped, duplicates dropped: ${evil.patterns.map { it.id }}")
    check(evil.patterns[1].name.length == 32 && evil.patterns[1].segments[0].durationMs == 2000, "a huge name and duration are clamped, not trusted")
    check(evil.assignedTo(4) == "p1" && evil.assignedTo(99) == null && evil.assignedTo(2) == null, "bad assignments dropped")
    // start from a built-in
    val fromBuiltIn = CustomHaptics.segmentsOf(HapticPlan.builtIn(HapticPlan.CLICK)); check(fromBuiltIn.size == 1 && fromBuiltIn[0].durationMs == 18 && fromBuiltIn[0].amp == 100, "built-in as segments")
    check(CustomHaptics.validate(CustomHaptics.segmentsOf(HapticPlan.builtIn(HapticPlan.ROUGH))) != null, "every built-in can be edited")

    if (failed > 0) { println("$failed FAILED"); System.exit(1) }
    println("ALL PASSED")
}
