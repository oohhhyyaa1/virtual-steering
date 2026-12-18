// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\AimMath.kt android\src\com\virtualsteering\ShooterAim.kt android\test\ShooterAimTest.kt -include-runtime -d aim2.jar && java -jar aim2.jar
import com.virtualsteering.ShooterAim
import kotlin.math.abs

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }

val P = ShooterAim.Params(sens = 1f, dp = 1f)
var clockNs = 0L
fun aim() = ShooterAim { clockNs }

/** A finger dragging right at [pxPerSec], touch events every [evMs] ms, sender stepping every 8.33 ms for [ms] ms. Returns the last output. */
fun swipe(a: ShooterAim, pxPerSec: Float, ms: Int, evMs: Int = 8, p: ShooterAim.Params = P, startMs: Long = 1000, down: Boolean = true): Float {
    var x = 100f; val y = 200f
    var t = startMs
    if (down) a.down(0, x, y, t, claimed = true, isAim = true)
    var nextEv = t + evMs; var nextTick = t.toDouble()
    val end = t + ms
    var now = t
    while (now < end) {
        now += 1
        clockNs = now * 1_000_000L
        if (now >= nextEv) { x += pxPerSec * evMs / 1000f; a.move(0, x, y, now, false, 1f); nextEv += evMs }
        if (now >= nextTick) { clockNs = now * 1_000_000L; a.step(0.00833f, p); nextTick += 8.33 }
    }
    return a.outX
}

fun main() {
    // a still finger gives nothing
    run { val a = aim(); a.down(0, 10f, 10f, 0, true, true); for (i in 0 until 50) { clockNs = 1_000_000_000L + i * 8_330_000L; a.step(0.00833f, P) }; check(a.outX == 0f && a.outY == 0f, "still finger") }
    // moving right pushes the stick right (positive), proportional to speed, and is the same at 60 and 240 Hz touch rates
    run {
        val slow = swipe(aim(), 120f, 400); val fast = swipe(aim(), 300f, 400)
        check(slow > 0.05f && fast > slow, "faster swipe, bigger stick: $slow < $fast")
        val a60 = swipe(aim(), 200f, 400, evMs = 16); val a240 = swipe(aim(), 200f, 400, evMs = 4)
        check(abs(a60 - a240) < 0.06f, "touch rate independent: $a60 vs $a240")
    }
    // moving left is negative; a finger moving down gives outY (screen down = stick down = negative via the sign in step)
    run { check(swipe(aim(), -200f, 400) < -0.05f, "left is negative") }
    // after the finger stops for 50 ms the camera stops
    run {
        val a = aim(); swipe(a, 250f, 300)
        var now = 1300L; repeat(60) { now += 8; clockNs = now * 1_000_000L; a.step(0.00833f, P) }
        check(a.outX == 0f, "stops when the finger rests: ${a.outX}")
    }
    // a flick faster than a full stick keeps turning a little after it stops (the bank), then ends
    run {
        val a = aim(); swipe(a, 2500f, 150)
        var now = 1150L; var sum = 0f; repeat(200) { now += 8; clockNs = now * 1_000_000L; a.step(0.00833f, P); sum += a.outX }
        check(sum > 0.3f, "flick is played out after the finger stops: $sum")
        check(a.outX == 0f, "and ends")
    }
    // touching AIM again stops a coasting camera at once (clearBank); without it the flick is still being played out
    run {
        fun after10(touch: Boolean): Float {
            val a = aim(); swipe(a, 2500f, 150)
            if (touch) a.down(1, 50f, 50f, 1160, claimed = true, isAim = true)
            var now = 1160L; repeat(12) { now += 8; clockNs = now * 1_000_000L; a.step(0.00833f, P) }
            return a.outX
        }
        check(after10(false) > 0.1f && after10(true) == 0f, "touch stops the coast: ${after10(false)} vs ${after10(true)}")
    }
    // vertical speed factor only scales the vertical axis
    run {
        val a = aim(); val b = aim(); val half = ShooterAim.Params(sens = 1f, sensY = 0.5f, dp = 1f)
        var xa = 100f; var ya = 100f; var xb = 100f; var yb = 100f; var t = 1000L
        a.down(0, xa, ya, t, true, true); b.down(0, xb, yb, t, true, true)
        repeat(60) { t += 8; xa += 1.5f; ya += 1.5f; xb += 1.5f; yb += 1.5f; a.move(0, xa, ya, t, false, 1f); b.move(0, xb, yb, t, false, 1f); clockNs = t * 1_000_000L; a.step(0.008f, P); b.step(0.008f, half) }
        check(abs(b.outY / b.outX) < abs(a.outY / a.outX) * 0.7f, "vertical factor: ${a.outY / a.outX} vs ${b.outY / b.outX}")
    }
    // stick mode: offset from the touch point; lifting the owner centers it; a non-owner lifting does not
    run {
        val a = aim(); val sp = ShooterAim.Params(sens = 1f, lookStick = true, dp = 1f)
        a.down(0, 100f, 100f, 0, true, true); a.move(0, 170f, 100f, 10, true, 1f)
        repeat(20) { a.step(0.008f, sp) }
        check(a.outX > 0.5f && abs(a.outY) < 0.01f, "stick mode right: ${a.outX}")
        a.up(5, wasOwner = false); repeat(20) { a.step(0.008f, sp) }; check(a.outX > 0.5f, "non-owner lift ignored")
        a.up(0, wasOwner = true); repeat(40) { a.step(0.008f, sp) }; check(a.outX == 0f, "owner lift centers")
    }
    // clearAll and neutral
    run {
        fun after10(clear: Boolean): Float {
            val a = aim(); swipe(a, 2000f, 150); if (clear) a.clearAll()
            var now = 1160L; repeat(12) { now += 8; clockNs = now * 1_000_000L; a.step(0.00833f, P) }
            return a.outX
        }
        check(after10(false) > 0.1f && after10(true) == 0f, "clearAll stops the coast: ${after10(false)} vs ${after10(true)}")
        val b = aim(); swipe(b, 500f, 200); b.neutral(); check(b.outX == 0f && b.outY == 0f, "neutral")
    }
    // a pause then a new touch starts from rest (no speed carried over)
    run {
        val a = aim(); swipe(a, 300f, 300); var now = 1400L; repeat(30) { now += 8; clockNs = now * 1_000_000L; a.step(0.00833f, P) }
        a.down(1, 10f, 10f, now, claimed = true, isAim = false)
        clockNs = now * 1_000_000L + 8_000_000L; a.step(0.00833f, P); check(abs(a.outX) < 0.02f, "new owner starts from rest")
    }
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED"); if (failed != 0) System.exit(1)
}
