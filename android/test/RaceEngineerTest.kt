// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\{V2Wire,Telemetry,JsonLite,RaceEngineer}.kt android\test\RaceEngineerTest.kt -include-runtime -nowarn -d x.jar
import com.virtualsteering.*

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }

fun frame(valid: Int, state: Int = 2, lap: Int = 1, last: Long = 0, best: Long = 0, fuel: Float = 30f, cap: Float = 60f, temp: Float = 90f,
          pos: Int = 3, flags: Int = 0, flight: Telemetry.Flight? = null) =
    Telemetry(valid, 1, state, 50f, 6000f, 8000f, 3, fuel, cap, temp, 100f, floatArrayOf(80f, 80f, 80f, 80f), lap, 5000, last, best, pos, flags, 0.5f, 0f, 0f, flight)

val ALL = Telemetry.LAP or Telemetry.LAST_LAP or Telemetry.FUEL or Telemetry.FUEL_CAP or Telemetry.ENGINE_TEMP or Telemetry.POSITION or Telemetry.FLAGS

fun main() {
    var t = 0L
    fun eng(cfg: VoiceConfig = VoiceConfig(enabled = true)) = RaceEngineer(cfg) { t }.also { t = 100_000 }
    fun texts(l: List<Announcement>) = l.joinToString(" | ") { it.text }

    // off by default, and silent while paused, in a menu or in a replay
    check(RaceEngineer(VoiceConfig()) { 0 }.onFrame(frame(ALL, lap = 1)).isEmpty(), "disabled says nothing")
    run { val e = eng(); e.onFrame(frame(ALL, lap = 1)); for (s in listOf(0, 1, 3, 4)) check(e.onFrame(frame(ALL, state = s, lap = 2, last = 90_000)).isEmpty(), "state $s is silent") }

    // laps: the first frame only seeds; a new lap says the time; a personal best says so; a slower lap says by how much
    run {
        val e = eng()
        check(e.onFrame(frame(ALL, lap = 1)).isEmpty(), "first frame is not an event")
        val l1 = e.onFrame(frame(ALL, lap = 2, last = 90_000)); check(texts(l1) == "Lap 1, 1 minute 30.0.", "lap time spoken: ${texts(l1)}")
        val l2 = e.onFrame(frame(ALL, lap = 3, last = 88_000)); check(texts(l2) == "Personal best, 1 minute 28.0.", "personal best: ${texts(l2)}")
        val l3 = e.onFrame(frame(ALL, lap = 4, last = 91_000)); check(l3.size == 2 && l3[1].text == "3.0 seconds off your best." && l3[0].text.startsWith("Lap 3"), "slower lap: ${texts(l3)}")
        check(e.onFrame(frame(ALL, lap = 4, last = 91_000)).isEmpty(), "the same lap is not announced twice")
        val l4 = e.onFrame(frame(ALL, lap = 5, last = 88_300)); check(l4.size == 1 && !l4[0].text.contains("off your best"), "0.3 s slower is not worth saying: ${texts(l4)}")
        // laps counter going backwards (a new session) never announces
        check(e.onFrame(frame(ALL, lap = 1)).isEmpty(), "a lap counter reset is silent")
        // a lap with no valid time still says it was completed
        val e2 = eng(); e2.onFrame(frame(Telemetry.LAP, lap = 1)); check(texts(e2.onFrame(frame(Telemetry.LAP, lap = 2))) == "Lap 1 complete.", "no lap time")
        // category switches
        val e3 = eng(VoiceConfig(enabled = true, laps = false, bestLap = false, slowerLap = false)); e3.onFrame(frame(ALL, lap = 1)); check(e3.onFrame(frame(ALL, lap = 2, last = 90_000)).isEmpty(), "lap category off")
    }

    // fuel: once when it falls below the limit, again only after a refuel; never from an invalid value
    run {
        val e = eng(); check(e.onFrame(frame(ALL, fuel = 30f)).isEmpty(), "enough fuel")
        val w = e.onFrame(frame(ALL, fuel = 6f)); check(w.size == 1 && w[0].priority == Announcement.WARNING && w[0].text.startsWith("Low fuel, 10 percent"), "low fuel: ${texts(w)}")
        t += 60_000; check(e.onFrame(frame(ALL, fuel = 5f)).isEmpty(), "not repeated")
        e.onFrame(frame(ALL, fuel = 55f)); t += 60_000; check(e.onFrame(frame(ALL, fuel = 5f)).size == 1, "after a refuel it warns again")
        val e2 = eng(); check(e2.onFrame(frame(ALL and Telemetry.FUEL.inv(), fuel = 0f)).isEmpty(), "an unreported fuel value is never spoken")
        check(e2.onFrame(frame(ALL and Telemetry.FUEL_CAP.inv(), fuel = 1f, cap = 0f)).isEmpty(), "no capacity, no percentage")
    }
    // engine temperature
    run {
        val e = eng(); check(e.onFrame(frame(ALL, temp = 100f)).isEmpty(), "cool")
        val w = e.onFrame(frame(ALL, temp = 121f)); check(texts(w) == "Engine temperature high, 121 degrees.", "hot: ${texts(w)}")
        check(e.onFrame(frame(ALL, temp = 125f)).isEmpty(), "not repeated while hot")
        e.onFrame(frame(ALL, temp = 100f)); t += 40_000; check(e.onFrame(frame(ALL, temp = 122f)).size == 1, "again after it cooled and the cooldown")
    }
    // position: the first value is learned, a flicker is ignored, a stable change is announced
    run {
        val e = eng(); check(e.onFrame(frame(ALL, pos = 5)).isEmpty(), "first position is not announced")
        t += 200; e.onFrame(frame(ALL, pos = 4)); t += 300; e.onFrame(frame(ALL, pos = 5)); t += 2000
        check(e.onFrame(frame(ALL, pos = 5)).isEmpty(), "a flicker is not an overtake")
        e.onFrame(frame(ALL, pos = 4)); t += 1600; check(texts(e.onFrame(frame(ALL, pos = 4))) == "Up to position 4.", "overtake")
        e.onFrame(frame(ALL, pos = 6)); t += 1600; check(texts(e.onFrame(frame(ALL, pos = 6))) == "Down to position 6.", "overtaken")
    }
    // pit limiter
    run {
        val e = eng(); check(e.onFrame(frame(ALL, flags = 0)).isEmpty(), "seed")
        check(texts(e.onFrame(frame(ALL, flags = Telemetry.FLAG_PIT))) == "Pit limiter on.", "on")
        check(e.onFrame(frame(ALL, flags = Telemetry.FLAG_PIT)).isEmpty(), "no repeat")
        check(texts(e.onFrame(frame(ALL, flags = 0))) == "Pit limiter off.", "off")
    }
    // flight: high G only with flight data, with a cooldown
    run {
        val e = eng(); val fl = { g: Float -> Telemetry.Flight(60f, 1000f, 0f, 90f, 0f, 0f, g, 0f, false) }
        check(e.onFrame(frame(Telemetry.GFORCE, flight = fl(2f))).isEmpty(), "normal G")
        check(texts(e.onFrame(frame(Telemetry.GFORCE, flight = fl(-6.2f)))) == "High G, 6.2.", "high G")
        check(e.onFrame(frame(Telemetry.GFORCE, flight = fl(7f))).isEmpty(), "G cooldown")
        check(eng().onFrame(frame(Telemetry.GFORCE, flight = null)).isEmpty(), "no flight data, no G")
    }

    // config: round trip, clamps, garbage
    run {
        val c = VoiceConfig(enabled = true, fuel = false, lowFuelPct = 20, rate = 1.5f); val r = VoiceConfig.fromJson(c.toJson())
        check(r.enabled && !r.fuel && r.lowFuelPct == 20 && r.rate == 1.5f && r.laps, "round trip")
        val bad = VoiceConfig.fromJson("""{"lowFuelPct":9999,"rate":-4,"volume":50,"cooldownSec":0,"enabled":"yes"}""")
        check(bad.lowFuelPct == 50 && bad.rate == 0.5f && bad.volume == 1f && bad.cooldownSec == 5 && !bad.enabled, "clamped, wrong types ignored")
        check(!VoiceConfig.fromJson("{{{").enabled && !VoiceConfig.fromJson(null).enabled && !VoiceConfig.fromJson("[]").enabled, "garbage gives defaults (off)")
    }
    // queue: warnings first, same topic replaced, bounded
    run {
        val q = SpeechQueue(3)
        q.add(Announcement("lap", "lap", Announcement.INFO)); q.add(Announcement("pos", "pos", Announcement.NORMAL)); q.add(Announcement("fuel", "fuel", Announcement.WARNING))
        check(q.next()!!.key == "fuel" && q.next()!!.key == "pos" && q.next()!!.key == "lap" && q.next() == null, "order by priority")
        q.add(Announcement("a", "old", Announcement.INFO)); q.add(Announcement("a", "new", Announcement.INFO)); check(q.size == 1 && q.next()!!.text == "new", "replaced")
        for (i in 0 until 10) q.add(Announcement("k$i", "x", if (i == 9) Announcement.WARNING else Announcement.INFO))
        check(q.size == 3 && q.next()!!.key == "k9", "bounded, the warning survives")
    }
    check(RaceEngineer.spokenTime(83_400) == "1 minute 23.4" && RaceEngineer.spokenTime(59_900) == "59.9 seconds" && RaceEngineer.spokenTime(125_000) == "2 minutes 5.0", "spoken time")

    if (failed > 0) { println("$failed FAILED"); System.exit(1) }
    println("ALL PASSED")
}
