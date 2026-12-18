// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\TouchOwnership.kt android\test\TouchOwnershipTest.kt -include-runtime -d touch.jar && java -jar touch.jar
import com.virtualsteering.TouchOwnership

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }
class C(val name: String)

fun main() {
    val gas = C("gas"); val brake = C("brake"); val aim = C("aim"); val fire = C("fire")

    // each finger stays on the control it went down on
    run {
        val t = TouchOwnership<C>()
        t.down(0, gas); t.down(1, brake)
        check(t.controlOf(0) === gas && t.controlOf(1) === brake && t.controlOf(2) == null, "fingers keep their controls")
        check(t.up(0) === gas && !t.holds(gas) && t.holds(brake), "lifting gas leaves brake held")
        check(t.up(0) == null, "a finger that already lifted owns nothing")
    }
    // two fingers on one control: the control is released only when the last one lifts
    run {
        val t = TouchOwnership<C>()
        t.down(0, gas); t.down(1, gas)
        check(t.up(0) === gas && t.holds(gas), "still held by the second finger")
        check(t.up(1) === gas && !t.holds(gas), "released by the last")
    }
    // camera: AIM takes over from FIRE; a second FIRE finger does not
    run {
        val t = TouchOwnership<C>()
        t.down(0, fire); check(t.claimAim(0, false) && t.isAimOwner(0), "FIRE gets the camera when nobody has it")
        t.down(1, fire); check(!t.claimAim(1, false) && t.isAimOwner(0), "second FIRE finger does not")
        t.down(2, aim); check(t.claimAim(2, true) && t.isAimOwner(2) && !t.isAimOwner(0), "AIM takes it over")
        check(!t.releaseAim(0) && t.isAimOwner(2), "a non-owner lifting changes nothing")
        t.up(0); t.up(1)
        check(t.releaseAim(2) && !t.isAimOwner(2), "the owner lifting frees the camera")
    }
    // a lifted owner whose entry is gone does not block the next FIRE finger
    run {
        val t = TouchOwnership<C>()
        t.down(0, fire); t.claimAim(0, false)
        t.up(0)   // lifted without releaseAim being called (e.g. an odd event order)
        t.down(1, fire); check(t.claimAim(1, false) && t.isAimOwner(1), "stale owner is replaced")
    }
    // cancel forgets everything, including the camera owner
    run {
        val t = TouchOwnership<C>()
        t.down(0, gas); t.down(1, aim); t.claimAim(1, true)
        t.clear()
        check(t.pointerIds().isEmpty() && !t.holds(gas) && !t.isAimOwner(1), "clear")
        t.down(5, fire); check(t.claimAim(5, false), "camera free after clear")
    }
    // pointer ids are reused by Android: a new finger with a recycled id replaces the old entry
    run {
        val t = TouchOwnership<C>()
        t.down(0, gas); t.up(0); t.down(0, brake)
        check(t.controlOf(0) === brake && !t.holds(gas), "recycled pointer id")
    }
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED"); if (failed != 0) System.exit(1)
}
