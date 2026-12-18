package com.virtualsteering

/**
 * User-made on-screen controls (feature E). Each one is a button that sends one or more of the 14 Xbox button bits with a chosen
 * behaviour; the PC turns those bits into keys or mouse buttons through the profile's own mapping, so no protocol change is needed. No
 * Android classes: the model, its JSON form, its storage and the press state machine are unit-tested on a PC.
 *
 * Behaviours: HOLD sends the bits while the finger is down; TAP sends one short pulse when the finger lifts (a cancelled touch sends
 * nothing); TOGGLE flips a latch when the finger lifts and sends the bits while it is latched; LONG sends the [Action.bit] pulse for a
 * short tap and the [Action.longBit] pulse when the finger stays down past [Action.longMs] (never both).
 */
enum class Behavior { HOLD, TAP, TOGGLE, LONG }
enum class Shape { RECT, ROUND }

object ActionLimits {
    const val MAX_ACTIONS = 24
    const val MAX_NAME = 24
    const val PULSE_MS = 60L
    const val MIN_LONG_MS = 250
    const val MAX_LONG_MS = 1500
    const val DEFAULT_LONG_MS = 450
    const val ALL_BITS = 0x3FFF           // the 14 Xbox button bits (Protocol.A .. Protocol.R_THUMB)
    const val ALL_MODES = 7               // bit 0 car, bit 1 plane, bit 2 shooter
    const val MIN_SIZE = 0.05f
}

data class Action(
    val id: String,
    val name: String,
    val behavior: Behavior = Behavior.HOLD,
    val bit: Int,                          // what it sends (one or more Xbox bits: a combination is pressed together)
    val longBit: Int = 0,                  // LONG only: what a long press sends
    val longMs: Int = ActionLimits.DEFAULT_LONG_MS,
    val shape: Shape = Shape.RECT,
    val modes: Int = ActionLimits.ALL_MODES,
    val x: Float = 0.5f, val y: Float = 0.5f, val w: Float = 0.16f, val h: Float = 0.14f,   // normalized, top-left corner and size
    val opacity: Float = 1f,
    val enabled: Boolean = true,
) {
    /** True when this action exists in the given Protocol.MODE_* (0 car, 1 plane, 2 shooter). */
    fun inMode(mode: Int) = mode in 0..2 && (modes shr mode) and 1 != 0
}

object ActionJson {
    class Result(val action: Action?, val error: String?)

    fun encode(a: Action): Map<String, Any?> = linkedMapOf(
        "id" to a.id, "name" to a.name, "behavior" to a.behavior.name.lowercase(), "bit" to a.bit.toDouble(), "longBit" to a.longBit.toDouble(),
        "longMs" to a.longMs.toDouble(), "shape" to a.shape.name.lowercase(), "modes" to a.modes.toDouble(),
        "x" to a.x.toDouble(), "y" to a.y.toDouble(), "w" to a.w.toDouble(), "h" to a.h.toDouble(), "opacity" to a.opacity.toDouble(), "enabled" to a.enabled)

    private fun num(m: Map<*, *>, k: String): Double? = (m[k] as? Double)?.takeIf { it.isFinite() }

    /** One action from parsed JSON. Everything is clamped into range; an action that would send nothing is refused. */
    fun decode(v: Any?, fallbackId: String): Result {
        val m = v as? Map<*, *> ?: return Result(null, "not an object")
        val bit = (num(m, "bit") ?: 0.0).toLong().coerceIn(0, Int.MAX_VALUE.toLong()).toInt() and ActionLimits.ALL_BITS
        if (bit == 0) return Result(null, "sends no button")
        val behavior = Behavior.values().firstOrNull { it.name.equals(m["behavior"] as? String, true) } ?: Behavior.HOLD
        val longBit = (num(m, "longBit") ?: 0.0).toLong().coerceIn(0, Int.MAX_VALUE.toLong()).toInt() and ActionLimits.ALL_BITS
        val w = (num(m, "w") ?: 0.16).toFloat().coerceIn(ActionLimits.MIN_SIZE, 1f)
        val h = (num(m, "h") ?: 0.14).toFloat().coerceIn(ActionLimits.MIN_SIZE, 1f)
        val id = (m["id"] as? String)?.filter { it.isLetterOrDigit() || it == '_' }?.take(40)?.ifEmpty { null } ?: fallbackId
        return Result(Action(
            id = id,
            name = ((m["name"] as? String) ?: "ACTION").trim().take(ActionLimits.MAX_NAME).ifEmpty { "ACTION" },
            behavior = if (behavior == Behavior.LONG && longBit == 0) Behavior.TAP else behavior,   // a long press with no long target is just a tap
            bit = bit, longBit = longBit,
            longMs = (num(m, "longMs") ?: ActionLimits.DEFAULT_LONG_MS.toDouble()).toInt().coerceIn(ActionLimits.MIN_LONG_MS, ActionLimits.MAX_LONG_MS),
            shape = Shape.values().firstOrNull { it.name.equals(m["shape"] as? String, true) } ?: Shape.RECT,
            modes = ((num(m, "modes") ?: ActionLimits.ALL_MODES.toDouble()).toInt() and ActionLimits.ALL_MODES).let { if (it == 0) ActionLimits.ALL_MODES else it },
            x = (num(m, "x") ?: 0.5).toFloat().coerceIn(0f, 1f - w), y = (num(m, "y") ?: 0.5).toFloat().coerceIn(0f, 1f - h), w = w, h = h,
            opacity = (num(m, "opacity") ?: 1.0).toFloat().coerceIn(0.2f, 1f),
            enabled = m["enabled"] as? Boolean ?: true), null)
    }

    fun encodeAll(list: List<Action>) = JsonLite.write(linkedMapOf("v" to 1.0, "actions" to list.map { encode(it) }))

    /** A stored or pasted list. Bad entries are dropped (with a note), duplicates get new ids, the list is capped. Never throws. */
    class ListResult(val actions: List<Action>, val warnings: List<String>)
    fun decodeAll(text: String?): ListResult {
        if (text.isNullOrBlank()) return ListResult(emptyList(), emptyList())
        val warn = ArrayList<String>(); val out = ArrayList<Action>(); val seen = HashSet<String>()
        val root = try { JsonLite.parse(text) } catch (e: JsonError) { return ListResult(emptyList(), listOf("unreadable: ${e.message}")) }
        val m = root as? Map<*, *> ?: return ListResult(emptyList(), listOf("not an object"))
        if ((m["v"] as? Double ?: 1.0) > 1.0) return ListResult(emptyList(), listOf("made by a newer version"))
        val arr = m["actions"] as? List<*> ?: return ListResult(emptyList(), listOf("no actions"))
        for ((i, e) in arr.withIndex()) {
            if (out.size >= ActionLimits.MAX_ACTIONS) { warn += "more than ${ActionLimits.MAX_ACTIONS} actions: the rest were ignored"; break }
            val r = decode(e, "a$i")
            val a = r.action ?: run { warn += "action ${i + 1} skipped: ${r.error}"; null } ?: continue
            var id = a.id; while (!seen.add(id)) id += "x"
            out += if (id == a.id) a else a.copy(id = id)
        }
        return ListResult(out, warn)
    }
}

/** The user's custom actions. [scope] is the settings scope (per game profile) the caller picked; storage is one JSON text. */
class ActionRepository(private val kv: KeyValueStore, private val key: String = "actions.v1",
                       private val newId: () -> String = { "c_" + java.lang.Long.toString(System.nanoTime(), 36) }) {
    fun list(): List<Action> = ActionJson.decodeAll(kv.get(key)).actions
    private fun save(l: List<Action>) { if (l.isEmpty()) kv.remove(key) else kv.put(key, ActionJson.encodeAll(l)) }

    /** Adds a new action (the id is replaced). Null when the limit is reached. */
    fun add(a: Action): Action? {
        val l = list(); if (l.size >= ActionLimits.MAX_ACTIONS) return null
        var id = newId(); while (l.any { it.id == id }) id += "x"
        val n = a.copy(id = id); save(l + n); return n
    }
    fun update(a: Action) { save(list().map { if (it.id == a.id) a else it }) }
    fun remove(id: String) { save(list().filter { it.id != id }) }
    fun duplicate(id: String): Action? = list().firstOrNull { it.id == id }?.let { add(it.copy(name = (it.name + " 2").take(ActionLimits.MAX_NAME), x = (it.x + 0.03f).coerceAtMost(1f - it.w), y = (it.y + 0.03f).coerceAtMost(1f - it.h))) }
    fun forMode(mode: Int): List<Action> = list().filter { it.enabled && it.inMode(mode) }
    fun export(): String = ActionJson.encodeAll(list())
    /** Imports a pasted list next to the existing actions (never replacing them). Returns how many were added, or null when nothing could be read. */
    fun import(text: String): Int? {
        val r = ActionJson.decodeAll(text); if (r.actions.isEmpty()) return null
        var n = 0; for (a in r.actions) { if (add(a) != null) n++ else break }
        return n
    }
}

/**
 * The press state of one custom action. The caller passes the time (milliseconds, any monotonic clock) so tests are exact.
 * [touchDown] / [touchUp] come from the UI thread, [bits] from the sender thread; the small lock is held for a few instructions.
 */
class ActionRuntime(val action: Action) {
    private val lock = Any()
    private var down = false
    private var downAt = 0L
    private var latched = false
    private var pulseBits = 0
    private var pulseUntil = Long.MIN_VALUE      // not 0: time 0 is a legitimate time
    private var longFired = false
    private var tapPending = false               // HOLD: a press that began and ended between two reads still counts once

    fun touchDown(now: Long) = synchronized(lock) { down = true; downAt = now; longFired = false; if (action.behavior == Behavior.HOLD) tapPending = true }

    /** [cancelled]: the system took the touch away (ACTION_CANCEL, palm rejection, focus loss): nothing is fired or flipped. */
    fun touchUp(now: Long, cancelled: Boolean) = synchronized(lock) {
        if (!down) return@synchronized
        down = false
        if (cancelled) return@synchronized
        when (action.behavior) {
            Behavior.TAP -> pulse(now, action.bit)
            Behavior.TOGGLE -> latched = !latched
            Behavior.LONG -> if (!longFired) pulse(now, action.bit)
            Behavior.HOLD -> {}
        }
    }

    private fun pulse(now: Long, b: Int) { pulseBits = b; pulseUntil = now + ActionLimits.PULSE_MS }

    /** The bits to send right now. */
    fun bits(now: Long): Int = synchronized(lock) {
        if (action.behavior == Behavior.LONG && down && !longFired && now - downAt >= action.longMs) { longFired = true; pulse(now, action.longBit) }
        var b = 0
        when (action.behavior) {
            Behavior.HOLD -> if (down || tapPending) b = action.bit
            Behavior.TOGGLE -> if (latched) b = action.bit
            else -> {}
        }
        tapPending = false
        if (now < pulseUntil) b = b or pulseBits
        b
    }

    /** Back to the safe state: nothing held, nothing latched, no pulse (touch cancelled, focus lost, mode change, link lost). */
    fun release() = synchronized(lock) { down = false; latched = false; pulseUntil = Long.MIN_VALUE; pulseBits = 0; longFired = false; tapPending = false }

    val isLatched: Boolean get() = synchronized(lock) { latched }
    val isDown: Boolean get() = synchronized(lock) { down }
}

/** Names of the 14 Xbox button bits in Protocol order, for the editor. */
object ActionTargets {
    val names = listOf("A", "B", "X", "Y", "LB", "RB", "BACK", "START", "D-UP", "D-DOWN", "D-LEFT", "D-RIGHT", "L-THUMB", "R-THUMB")
    fun describe(bits: Int): String = names.filterIndexed { i, _ -> bits and (1 shl i) != 0 }.joinToString(" + ").ifEmpty { "none" }
}
