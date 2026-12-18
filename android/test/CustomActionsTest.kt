// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\JsonLite.kt android\src\com\virtualsteering\DashboardRepository.kt android\src\com\virtualsteering\CustomActions.kt <plus the files DashboardRepository needs> android\test\CustomActionsTest.kt -include-runtime -nowarn -d x.jar
// Custom actions: JSON validation, storage, and the press behaviours (hold, tap, toggle, long press) with an injected clock.
import com.virtualsteering.*

var failures = 0
fun check(c: Boolean, msg: String) { if (!c) { println("FAIL: $msg"); failures++ } }
const val A = 1 shl 0; const val B = 1 shl 1; const val X = 1 shl 2; const val Y = 1 shl 3; const val LB = 1 shl 4; const val RB = 1 shl 5

fun act(b: Behavior, bit: Int = A, longBit: Int = 0, longMs: Int = 450) = Action("t", "T", b, bit, longBit, longMs)

fun main() {
    // ---- HOLD: bits while down; a press shorter than one read still counts once ----
    run {
        val r = ActionRuntime(act(Behavior.HOLD)); check(r.bits(0) == 0, "idle sends nothing")
        r.touchDown(100); check(r.bits(105) == A && r.bits(500) == A, "held while down")
        r.touchUp(600, false); check(r.bits(605) == 0, "released on lift")
        r.touchDown(1000); r.touchUp(1010, false); check(r.bits(1020) == A, "a tap between two reads is still seen"); check(r.bits(1021) == 0, "and only once")
    }
    // ---- TAP: one 60 ms pulse on lift, however long the press; a cancelled touch fires nothing ----
    run {
        val r = ActionRuntime(act(Behavior.TAP, A or B))
        r.touchDown(100); check(r.bits(150) == 0, "nothing while the finger is still down")
        r.touchUp(400, false); check(r.bits(401) == (A or B), "the combination pulses together"); check(r.bits(459) == (A or B), "pulse lasts 60 ms"); check(r.bits(460) == 0, "then stops")
        val c = ActionRuntime(act(Behavior.TAP)); c.touchDown(0); c.touchUp(50, true); check(c.bits(51) == 0, "a cancelled touch does not tap")
        val d = ActionRuntime(act(Behavior.TAP)); d.touchUp(10, false); check(d.bits(11) == 0, "a lift without a down does nothing")
    }
    // ---- TOGGLE: flips on each lift, sends while latched, cleanup clears it ----
    run {
        val r = ActionRuntime(act(Behavior.TOGGLE, X))
        r.touchDown(0); check(r.bits(10) == 0 && !r.isLatched, "not latched until the lift")
        r.touchUp(100, false); check(r.isLatched && r.bits(200) == X && r.bits(5000) == X, "latched stays on")
        r.touchDown(6000); r.touchUp(6050, false); check(!r.isLatched && r.bits(6100) == 0, "second tap turns it off")
        r.touchDown(7000); r.touchUp(7050, false); check(r.isLatched, "on again")
        r.release(); check(!r.isLatched && r.bits(7100) == 0, "release() clears the latch (focus lost, mode change, cancel)")
        val c = ActionRuntime(act(Behavior.TOGGLE, X)); c.touchDown(0); c.touchUp(30, true); check(!c.isLatched, "a cancelled touch does not flip it")
    }
    // ---- LONG: short tap sends the first target, a long press sends the second, never both ----
    run {
        val r = ActionRuntime(act(Behavior.LONG, A, B, 450))
        r.touchDown(0); r.touchUp(200, false); check(r.bits(201) == A && r.bits(259) == A && r.bits(260) == 0, "short tap sends bit once for 60 ms")
        r.touchDown(1000); check(r.bits(1400) == 0, "before the threshold nothing is sent"); check(r.bits(1450) == B, "at the threshold the long target pulses")
        check(r.bits(1509) == B && r.bits(1510) == 0, "for 60 ms"); r.touchUp(2000, false); check(r.bits(2001) == 0, "lifting after a long press sends no tap")
        r.touchDown(3000); check(r.bits(3449) == 0, "not yet"); r.touchUp(3449, false); check(r.bits(3450) == A, "lifting just before the threshold is a short tap")
        val c = ActionRuntime(act(Behavior.LONG, A, B, 450)); c.touchDown(0); c.touchUp(100, true); check(c.bits(101) == 0, "cancelled: nothing")
        val h = ActionRuntime(act(Behavior.LONG, A, B, 450)); h.touchDown(0); h.release(); check(h.bits(900) == 0, "release() while held: the long press never fires")
    }
    // time 0 and negative-looking start times are ordinary times
    run { val r = ActionRuntime(act(Behavior.TAP)); r.touchDown(0); r.touchUp(0, false); check(r.bits(0) == A && r.bits(60) == 0, "works at time 0") }

    // ---- JSON ----
    run {
        val a = Action("k1", "TORCH", Behavior.LONG, A or Y, LB, 600, Shape.ROUND, 5, 0.2f, 0.3f, 0.1f, 0.12f, 0.7f, true)
        val back = ActionJson.decodeAll(ActionJson.encodeAll(listOf(a))); check(back.warnings.isEmpty() && back.actions.size == 1, "round trip")
        val b = back.actions[0]; check(b.id == "k1" && b.name == "TORCH" && b.behavior == Behavior.LONG && b.bit == (A or Y) && b.longBit == LB && b.longMs == 600 &&
            b.shape == Shape.ROUND && b.modes == 5 && Math.abs(b.x - 0.2f) < 1e-6 && Math.abs(b.opacity - 0.7f) < 1e-6 && b.inMode(0) && !b.inMode(1) && b.inMode(2), "all fields survive")
    }
    run {
        val r = ActionJson.decodeAll("""{"v":1,"actions":[{"id":"a","name":"X","bit":0},{"id":"b","name":"  ","bit":99999999,"behavior":"nonsense","w":9,"h":-2,"x":5,"y":5,"opacity":7,"longMs":1,"modes":0},
            {"id":"b","name":"dup","bit":2,"behavior":"long"},"junk",{"bit":"x"}]}""")
        check(r.actions.size == 2, "entries that send nothing or are not objects are dropped: ${r.actions.size}"); check(r.warnings.size == 3, "each drop is reported")
        val b = r.actions[0]; check(b.bit == ActionLimits.ALL_BITS and 99999999, "bits are masked to the 14 Xbox buttons"); check(b.name == "ACTION", "blank name replaced")
        check(b.behavior == Behavior.HOLD && b.w == 1f && b.h == ActionLimits.MIN_SIZE && b.x == 0f && b.y <= 1f - b.h + 1e-6f, "size and position clamped inside the screen")
        check(b.opacity == 1f && b.longMs == ActionLimits.MIN_LONG_MS && b.modes == ActionLimits.ALL_MODES, "opacity, long-press time and modes clamped")
        check(r.actions[1].id != "b" && r.actions[1].behavior == Behavior.TAP, "duplicate id renamed; LONG without a long target becomes TAP")
    }
    check(ActionJson.decodeAll("not json").actions.isEmpty() && ActionJson.decodeAll("not json").warnings.isNotEmpty(), "garbage is a warning, not a crash")
    check(ActionJson.decodeAll("""{"v":9,"actions":[{"bit":1}]}""").actions.isEmpty(), "a newer format is refused")
    check(ActionJson.decodeAll(null).actions.isEmpty() && ActionJson.decodeAll("").warnings.isEmpty(), "nothing stored is fine")
    check(ActionJson.decodeAll("[".repeat(100)).actions.isEmpty(), "deep nesting is rejected")
    run { val many = (0..40).joinToString(",") { """{"id":"i$it","bit":1}""" }; val r = ActionJson.decodeAll("""{"v":1,"actions":[$many]}"""); check(r.actions.size == ActionLimits.MAX_ACTIONS, "capped at the limit") }

    // ---- repository ----
    run {
        var n = 0; val store = MemoryStore(); val repo = ActionRepository(store, newId = { "id${n++}" })
        check(repo.list().isEmpty() && repo.forMode(0).isEmpty(), "starts empty")
        val a = repo.add(Action("ignored", "LIGHTS", Behavior.TOGGLE, Y, modes = 1))!!; check(a.id == "id0", "id assigned by the repository")
        val b = repo.add(Action("x", "HORN", Behavior.HOLD, B))!!
        check(repo.list().size == 2 && repo.forMode(0).size == 2 && repo.forMode(1).size == 1 && repo.forMode(2).size == 1, "modes filter the list")
        repo.update(a.copy(name = "HEADLIGHTS", enabled = false)); check(repo.list()[0].name == "HEADLIGHTS" && repo.forMode(0).size == 1, "update and disable")
        check(repo.duplicate(b.id)!!.name == "HORN 2" && repo.list().size == 3, "duplicate")
        repo.remove(a.id); check(repo.list().size == 2 && repo.list().none { it.id == a.id }, "remove")
        val copy = ActionRepository(MemoryStore(), newId = { "n${n++}" }); check(copy.import(repo.export()) == 2 && copy.list().size == 2, "export / import round trip")
        check(copy.import("garbage") == null && copy.import(repo.export()) == 2 && copy.list().size == 4, "import adds, never replaces; garbage is refused")
        val full = ActionRepository(MemoryStore(), newId = { "f${n++}" }); repeat(ActionLimits.MAX_ACTIONS) { full.add(Action("", "A", Behavior.HOLD, A)) }; check(full.add(Action("", "A", Behavior.HOLD, A)) == null, "limit reached returns null")
        check(store.get("actions.v1") != null, "stored under one key"); val e = ActionRepository(MemoryStore()); e.add(Action("", "A", Behavior.HOLD, A)); e.remove(e.list()[0].id); check(e.list().isEmpty(), "removing the last one empties the store")
        val bad = MemoryStore(); bad.put("actions.v1", "{{{"); check(ActionRepository(bad).list().isEmpty(), "corrupt storage reads as empty")
    }
    check(ActionTargets.describe(A or RB) == "A + RB" && ActionTargets.describe(0) == "none" && ActionTargets.names.size == 14, "target names")

    println(if (failures == 0) "ALL PASSED" else "$failures FAILED"); if (failures != 0) System.exit(1)
}
