// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\WheelMath.kt android\src\com\virtualsteering\WeaponWheelState.kt android\test\WeaponWheelStateTest.kt -include-runtime -d ww.jar && java -jar ww.jar
import com.virtualsteering.WeaponWheelState

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }
class B(val name: String)

fun main() {
    val btn = B("wheel")
    val keys = listOf("PREV" to 0x10, "NEXT" to 0x20, "PAGE" to 0x40)

    // open / close
    run {
        val w = WeaponWheelState<B>()
        check(!w.isOpen && !w.chosen, "starts closed")
        w.open(btn, 3, 100f, 200f)
        check(w.isOpen && w.holder == 3 && !w.latched && w.pressX == 100f && w.pressY == 200f && !w.chosen, "opened by finger 3")
    }
    // pointing: nothing below the dead radius; stick follows; a tick only when changing slot
    run {
        val w = WeaponWheelState<B>(); w.open(btn, 0, 0f, 0f)
        check(!w.point(5f, 5f, 20f) && !w.chosen, "inside the dead radius")
        check(!w.point(100f, 0f, 20f) && w.x == 1f && w.y == 0f, "first slot: stick set, no tick")
        check(!w.point(100f, 5f, 20f), "same slot: no tick")
        check(w.point(0f, 100f, 20f) && w.y < 0f, "new slot: tick, finger down = stick down")
        check(!w.point(3f, 3f, 20f) && w.y < 0f, "a tiny move keeps the last choice")
    }
    // extra keys
    run {
        val w = WeaponWheelState<B>(); w.open(btn, 0, 0f, 0f)
        w.addFinger(1, "NEXT"); w.addFinger(2, "ring"); w.updateBits(keys)
        check(w.bits == 0x20 && w.hasKeyHeld("NEXT") && w.fingerName(2) == "ring", "NEXT held")
        w.addFinger(3, "PAGE"); w.updateBits(keys); check(w.bits == 0x60, "NEXT + PAGE")
        check(w.removeFinger(1) && !w.removeFinger(1), "remove once"); w.updateBits(keys); check(w.bits == 0x40, "PAGE only")
    }
    // normal release holds the choice for a moment, then lets go
    run {
        val w = WeaponWheelState<B>(commitNs = 70_000_000L); w.open(btn, 0, 0f, 0f); w.point(0f, -100f, 20f)
        w.releaseHolder(0, fire = true, latchMode = false, nowNs = 1_000_000_000L)
        check(!w.isOpen && !w.chosen && w.bits == 0, "closed, stick back to center")
        check(w.commitActive(1_050_000_000L) && w.commitStickY > 0f, "choice still on the stick at +50 ms")
        check(!w.commitActive(1_080_000_000L), "gone after 70 ms")
    }
    // a release with nothing chosen holds nothing
    run {
        val w = WeaponWheelState<B>(); w.open(btn, 0, 0f, 0f)
        w.releaseHolder(0, true, false, 0L); check(!w.commitActive(1L), "no choice, no hold")
    }
    // cancel never leaves a selection (fire = false), and close() clears a pending hold too
    run {
        val w = WeaponWheelState<B>(); w.open(btn, 0, 0f, 0f); w.point(100f, 0f, 20f)
        w.releaseHolder(0, fire = false, latchMode = false, nowNs = 0L)
        check(!w.isOpen && !w.commitActive(1L), "cancelled release holds nothing")
        w.open(btn, 0, 0f, 0f); w.point(100f, 0f, 20f); w.releaseHolder(0, true, false, 0L); check(w.commitActive(1L), "hold pending")
        w.close(); check(!w.commitActive(1L), "close() clears it")
    }
    // latch mode: a normal release keeps the wheel open, a cancel closes it
    run {
        val w = WeaponWheelState<B>(); w.open(btn, 4, 0f, 0f); w.point(100f, 0f, 20f)
        w.releaseHolder(4, fire = true, latchMode = true, nowNs = 0L)
        check(w.isOpen && w.latched && w.chosen && !w.commitActive(1L), "latched open, choice kept")
        w.releaseHolder(9, fire = true, latchMode = true, nowNs = 0L); check(w.isOpen, "another finger lifting changes nothing")
        w.close(); check(!w.isOpen && !w.latched && !w.chosen, "closed")
        w.open(btn, 4, 0f, 0f); w.releaseHolder(4, fire = false, latchMode = true, nowNs = 0L); check(!w.isOpen, "cancel closes even in latch mode")
    }
    // only the holder finger releases it
    run { val w = WeaponWheelState<B>(); w.open(btn, 2, 0f, 0f); w.releaseHolder(5, true, false, 0L); check(w.isOpen, "other finger") }
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED"); if (failed != 0) System.exit(1)
}
