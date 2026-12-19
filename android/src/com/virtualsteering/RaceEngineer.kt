package com.virtualsteering

/**
 * Voice race engineer, the rules (no Android, no speech): reads telemetry frames and says what is worth saying. It only ever
 * speaks values the game reported (valid bits), never announces the same thing twice inside its cooldown, and never speaks while
 * the game is paused, in a menu or in a replay. Tests: android/test/RaceEngineerTest.kt.
 */
class VoiceConfig(
    var enabled: Boolean = false,
    var laps: Boolean = true, var bestLap: Boolean = true, var slowerLap: Boolean = true,
    var fuel: Boolean = true, var engineTemp: Boolean = true, var position: Boolean = true, var pit: Boolean = true, var flight: Boolean = true,
    var lowFuelPct: Int = 15, var tempLimitC: Int = 115, var gLimit: Float = 5f,
    var cooldownSec: Int = 30,
    var rate: Float = 1f, var volume: Float = 1f,
) {
    fun clamped(): VoiceConfig = apply {
        lowFuelPct = lowFuelPct.coerceIn(3, 50); tempLimitC = tempLimitC.coerceIn(60, 200); gLimit = gLimit.coerceIn(2f, 12f)
        cooldownSec = cooldownSec.coerceIn(5, 300); rate = rate.coerceIn(0.5f, 2f); volume = volume.coerceIn(0f, 1f)
    }
    fun toJson(): String = JsonLite.write(mapOf("v" to 1, "enabled" to enabled, "laps" to laps, "bestLap" to bestLap, "slowerLap" to slowerLap, "fuel" to fuel,
        "engineTemp" to engineTemp, "position" to position, "pit" to pit, "flight" to flight, "lowFuelPct" to lowFuelPct, "tempLimitC" to tempLimitC,
        "gLimit" to gLimit, "cooldownSec" to cooldownSec, "rate" to rate, "volume" to volume))
    companion object {
        /** Anything unreadable gives the defaults (voice off); a missing or wrong field keeps its default. */
        fun fromJson(text: String?): VoiceConfig {
            val c = VoiceConfig()
            val m = try { JsonLite.parse(text ?: return c) as? Map<*, *> } catch (_: JsonError) { null } ?: return c
            fun b(k: String, d: Boolean) = (m[k] as? Boolean) ?: d
            fun n(k: String, d: Double) = (m[k] as? Double)?.takeIf { it.isFinite() } ?: d
            c.enabled = b("enabled", false); c.laps = b("laps", true); c.bestLap = b("bestLap", true); c.slowerLap = b("slowerLap", true)
            c.fuel = b("fuel", true); c.engineTemp = b("engineTemp", true); c.position = b("position", true); c.pit = b("pit", true); c.flight = b("flight", true)
            c.lowFuelPct = n("lowFuelPct", 15.0).toInt(); c.tempLimitC = n("tempLimitC", 115.0).toInt(); c.gLimit = n("gLimit", 5.0).toFloat()
            c.cooldownSec = n("cooldownSec", 30.0).toInt(); c.rate = n("rate", 1.0).toFloat(); c.volume = n("volume", 1.0).toFloat()
            return c.clamped()
        }
    }
}

class Announcement(val key: String, val text: String, val priority: Int) {
    companion object { const val INFO = 0; const val NORMAL = 1; const val WARNING = 2 }
}

class RaceEngineer(var cfg: VoiceConfig = VoiceConfig(), private val clockMs: () -> Long = { System.nanoTime() / 1_000_000L }) {
    private var lastLap = -1
    private var bestSeen = 0L
    private var posShown = 0; private var posCandidate = 0; private var posSince = 0L
    private var pitOn: Boolean? = null
    private var fuelArmed = true; private var tempArmed = true
    private val lastSpoken = HashMap<String, Long>()

    fun reset() { lastLap = -1; bestSeen = 0; posShown = 0; posCandidate = 0; pitOn = null; fuelArmed = true; tempArmed = true; lastSpoken.clear() }

    /** What to say about this frame, most important first. Call a few times a second. */
    fun onFrame(t: Telemetry): List<Announcement> {
        if (!cfg.enabled || t.sessionState != SESSION_DRIVING) return emptyList()   // paused, menu and replay stay silent
        val now = clockMs(); val out = ArrayList<Announcement>(2)
        fun say(key: String, text: String, pri: Int, cool: Boolean) {
            if (cool) { val last = lastSpoken[key]; if (last != null && now - last < cfg.cooldownSec * 1000L) return }
            lastSpoken[key] = now; out.add(Announcement(key, text, pri))
        }

        if (t.has(Telemetry.LAP)) {
            if (lastLap >= 0 && t.lap > lastLap) {
                val last = if (t.has(Telemetry.LAST_LAP)) t.lastLapMs else 0L
                if (last > 0L) {
                    val prevBest = bestSeen
                    val pb = prevBest == 0L || last < prevBest
                    if (cfg.bestLap && pb && prevBest != 0L) say("pb", "Personal best, ${spokenTime(last)}.", Announcement.NORMAL, false)
                    else if (cfg.laps) say("lap", "Lap ${t.lap - 1}, ${spokenTime(last)}.", Announcement.INFO, false)
                    if (cfg.slowerLap && !pb && prevBest != 0L && last - prevBest >= 500L)
                        say("slow", "${"%.1f".format((last - prevBest) / 1000.0)} seconds off your best.", Announcement.INFO, false)
                    if (pb) bestSeen = last
                } else if (cfg.laps) say("lap", "Lap ${t.lap - 1} complete.", Announcement.INFO, false)
            }
            lastLap = t.lap
        }
        if (t.has(Telemetry.BEST_LAP) && t.bestLapMs > 0 && (bestSeen == 0L || t.bestLapMs < bestSeen)) bestSeen = t.bestLapMs

        if (cfg.fuel && t.has(Telemetry.FUEL) && t.has(Telemetry.FUEL_CAP) && t.fuelCap > 0f) {
            val pct = t.fuel / t.fuelCap * 100f
            if (pct < cfg.lowFuelPct && fuelArmed) { fuelArmed = false; say("fuel", "Low fuel, ${pct.toInt()} percent.", Announcement.WARNING, true) }
            else if (pct > cfg.lowFuelPct + 5) fuelArmed = true                       // refuelled: warn again next time
        }
        if (cfg.engineTemp && t.has(Telemetry.ENGINE_TEMP)) {
            if (t.engineTemp > cfg.tempLimitC && tempArmed) { tempArmed = false; say("temp", "Engine temperature high, ${t.engineTemp.toInt()} degrees.", Announcement.WARNING, true) }
            else if (t.engineTemp < cfg.tempLimitC - 5) tempArmed = true
        }
        if (cfg.position && t.has(Telemetry.POSITION) && t.position > 0) {
            if (posShown == 0) { posShown = t.position; posCandidate = t.position; posSince = now }        // the first value is only learned, not announced
            else if (t.position != posCandidate) { posCandidate = t.position; posSince = now }
            else if (posCandidate != posShown && now - posSince >= POSITION_STABLE_MS) {
                val up = posCandidate < posShown; posShown = posCandidate
                say("pos", (if (up) "Up to position " else "Down to position ") + posShown + ".", Announcement.NORMAL, false)
            }
        }
        if (cfg.pit && t.has(Telemetry.FLAGS)) {
            val on = t.flags and Telemetry.FLAG_PIT != 0
            if (pitOn != null && pitOn != on) say("pit", if (on) "Pit limiter on." else "Pit limiter off.", Announcement.NORMAL, false)
            pitOn = on
        }
        if (cfg.flight && t.has(Telemetry.GFORCE) && t.flight != null && Math.abs(t.flight.gForce) > cfg.gLimit)
            say("g", "High G, ${"%.1f".format(Math.abs(t.flight.gForce))}.", Announcement.WARNING, true)

        out.sortByDescending { it.priority }
        return out
    }

    companion object {
        const val SESSION_DRIVING = 2
        const val POSITION_STABLE_MS = 1500L
        /** "1 minute 23.4" style that a speech engine reads naturally. */
        fun spokenTime(ms: Long): String {
            val total = ms / 1000.0; val m = (total / 60).toInt(); val s = total - m * 60
            return if (m > 0) "$m minute${if (m == 1) "" else "s"} ${"%.1f".format(s)}" else "${"%.1f".format(s)} seconds"
        }
    }
}

/** A small priority queue between the rules and the speech engine: a warning goes first, repeats are dropped, old chatter is shed. */
class SpeechQueue(private val max: Int = 4) {
    private val q = ArrayList<Announcement>()
    @Synchronized fun add(a: Announcement) {
        q.removeAll { it.key == a.key }                                              // a newer line about the same thing replaces the old one
        q.add(a)
        while (q.size > max) q.remove(q.minWithOrNull(compareBy<Announcement> { it.priority })!!)    // shed the least important (oldest of them)
    }
    /** Highest priority first, then oldest. */
    @Synchronized fun next(): Announcement? = q.maxWithOrNull(compareBy<Announcement> { it.priority }.thenByDescending { -q.indexOf(it) })?.also { q.remove(it) }
    @Synchronized fun clear() = q.clear()
    val size: Int @Synchronized get() = q.size
}
