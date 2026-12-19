package com.virtualsteering

/**
 * The user's own vibration patterns (no Android, tests: android/test/CustomHapticsTest.kt).
 *
 * A pattern is a list of segments, each a duration and an amplitude (0 = a pause). An event (ABS, gear shift, ...) can use one instead of
 * its built-in pattern. The PC keeps sending the same pattern numbers; the phone swaps the waveform, so nothing changes in the protocol and
 * older PCs work. Android only allows control of duration and amplitude: there is no frequency control, and a phone without amplitude control
 * (see Feedback.amplitudeControl) plays any amplitude above 0 at full strength.
 */
class HapticSegment(val durationMs: Int, val amp: Int)   // amp 0..100 (% of the effect's strength), 0 = pause

class CustomPattern(val id: String, val name: String, val segments: List<HapticSegment>) {
    val lengthMs: Int get() = segments.sumOf { it.durationMs }

    /** Alternating off/on timings exactly like the built-in waves (index 0 = a zero delay, odd indexes = on), so a phone without amplitude control plays it right. */
    fun toWave(): HapticPlan.Wave {
        val t = ArrayList<Long>(); val s = ArrayList<Float>()
        t.add(0); s.add(0f)                                                   // index 0: off (the delay)
        for (g in segments) {
            val on = g.amp > 0; val nextIsOn = t.size % 2 == 1                // odd index = an "on" slot
            if (on) {
                if (!nextIsOn) { t.add(0); s.add(0f) }                       // two "on" segments in a row: a zero-length gap keeps the alternation
                t.add(g.durationMs.toLong()); s.add(g.amp / 100f)
            } else if (nextIsOn) {
                t[t.size - 1] = t[t.size - 1] + g.durationMs                 // a pause right after a pause: extend it
            } else { t.add(g.durationMs.toLong()); s.add(0f) }
        }
        return HapticPlan.Wave(t.toLongArray(), s.toFloatArray())
    }
}

/** The events a pattern can be assigned to: the PC's pattern numbers (HapticPlan) with plain names. Pattern 0 (steady) is the game's own rumble and is not replaceable. */
object HapticEvents {
    class Event(val pattern: Int, val label: String)
    val all = listOf(
        Event(HapticPlan.BUZZ, "Engine (RPM)"), Event(HapticPlan.CLICK, "Gear shift"), Event(HapticPlan.PULSES, "ABS"),
        Event(HapticPlan.SLIP, "Wheel slip"), Event(HapticPlan.ROUGH, "Kerbs and off-road"), Event(HapticPlan.IMPACT, "Collision"),
    )
}

class CustomHaptics(patterns: List<CustomPattern> = emptyList(), assignments: Map<Int, String> = emptyMap()) {
    private val list = ArrayList(patterns)
    private val assign = HashMap(assignments)
    val patterns: List<CustomPattern> get() = list
    fun assignedTo(pattern: Int): String? = assign[pattern]?.takeIf { id -> list.any { it.id == id } }

    fun get(id: String) = list.firstOrNull { it.id == id }
    fun add(name: String, segments: List<HapticSegment>): CustomPattern? {
        if (list.size >= MAX_PATTERNS) return null
        val clean = validate(segments) ?: return null
        val id = uniqueId(); return CustomPattern(id, name.trim().take(MAX_NAME).ifBlank { "Pattern" }, clean).also { list.add(it) }
    }
    fun update(id: String, name: String, segments: List<HapticSegment>): Boolean {
        val i = list.indexOfFirst { it.id == id }; if (i < 0) return false
        val clean = validate(segments) ?: return false
        list[i] = CustomPattern(id, name.trim().take(MAX_NAME).ifBlank { list[i].name }, clean); return true
    }
    fun rename(id: String, name: String): Boolean { val p = get(id) ?: return false; return update(id, name, p.segments) }
    fun duplicate(id: String): CustomPattern? { val p = get(id) ?: return null; return add(p.name + " copy", p.segments) }
    /** Deleting a pattern returns its events to their built-in pattern. */
    fun delete(id: String) { list.removeAll { it.id == id }; assign.entries.removeAll { it.value == id } }
    fun assign(pattern: Int, id: String?) {
        if (HapticEvents.all.none { it.pattern == pattern }) return
        if (id == null) assign.remove(pattern) else if (get(id) != null) assign[pattern] = id
    }
    /** What to hand to HapticPlan.install. */
    fun overrides(): Map<Int, HapticPlan.Wave> = HapticEvents.all.mapNotNull { e -> assignedTo(e.pattern)?.let { id -> get(id)?.let { e.pattern to it.toWave() } } }.toMap()

    private fun uniqueId(): String { var n = 1; while (list.any { it.id == "p$n" }) n++; return "p$n" }

    fun toJson(): String = JsonLite.write(mapOf("v" to 1,
        "patterns" to list.map { mapOf("id" to it.id, "name" to it.name, "segments" to it.segments.map { g -> listOf(g.durationMs, g.amp) }) },
        "assign" to assign.entries.associate { it.key.toString() to it.value }))

    companion object {
        const val MAX_PATTERNS = 24; const val MAX_SEGMENTS = 24; const val MAX_NAME = 32
        const val MIN_SEGMENT_MS = 5; const val MAX_SEGMENT_MS = 2000; const val MAX_TOTAL_MS = 3000

        /** Clamps durations and amplitudes; refuses an empty pattern, one with nothing audible, one too long or with too many segments. Returns null if unusable. */
        fun validate(segments: List<HapticSegment>): List<HapticSegment>? {
            if (segments.isEmpty() || segments.size > MAX_SEGMENTS) return null
            val c = segments.map { HapticSegment(it.durationMs.coerceIn(MIN_SEGMENT_MS, MAX_SEGMENT_MS), it.amp.coerceIn(0, 100)) }
            if (c.none { it.amp > 0 } || c.sumOf { it.durationMs } > MAX_TOTAL_MS) return null
            return c
        }

        /** Unreadable or hostile text gives an empty set; single bad patterns are skipped; the built-in patterns are never affected. */
        fun fromJson(text: String?): CustomHaptics {
            val m = try { JsonLite.parse(text ?: return CustomHaptics()) as? Map<*, *> } catch (_: JsonError) { null } ?: return CustomHaptics()
            val pats = ArrayList<CustomPattern>()
            for (e in (m["patterns"] as? List<*>) ?: emptyList<Any>()) {
                if (pats.size >= MAX_PATTERNS) break
                val o = e as? Map<*, *> ?: continue
                val id = (o["id"] as? String)?.takeIf { it.length in 1..16 && it.all { c -> c.isLetterOrDigit() } } ?: continue
                if (pats.any { it.id == id }) continue
                val segs = ((o["segments"] as? List<*>) ?: continue).mapNotNull { s ->
                    val pair = s as? List<*> ?: return@mapNotNull null
                    val d = (pair.getOrNull(0) as? Double)?.takeIf { it.isFinite() } ?: return@mapNotNull null
                    val a = (pair.getOrNull(1) as? Double)?.takeIf { it.isFinite() } ?: return@mapNotNull null
                    HapticSegment(d.toInt(), a.toInt())
                }
                val clean = validate(segs) ?: continue
                pats.add(CustomPattern(id, ((o["name"] as? String) ?: "Pattern").take(MAX_NAME).ifBlank { "Pattern" }, clean))
            }
            val a = HashMap<Int, String>()
            ((m["assign"] as? Map<*, *>) ?: emptyMap<Any, Any>()).forEach { (k, v) ->
                val p = (k as? String)?.toIntOrNull(); val id = v as? String
                if (p != null && id != null && HapticEvents.all.any { it.pattern == p } && pats.any { it.id == id }) a[p] = id
            }
            return CustomHaptics(pats, a)
        }

        /** The built-in pattern as editable segments, so "start from the built-in" is one tap. */
        fun segmentsOf(w: HapticPlan.Wave): List<HapticSegment> =
            (1 until w.timings.size).map { HapticSegment(w.timings[it].toInt().coerceAtLeast(MIN_SEGMENT_MS), (w.share[it] * 100f).toInt().coerceIn(0, 100)) }
    }
}
