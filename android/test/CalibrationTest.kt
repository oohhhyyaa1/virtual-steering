// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\Calibration.kt android\test\CalibrationTest.kt -include-runtime -d cal.jar && java -jar cal.jar
import com.virtualsteering.Calibration
import com.virtualsteering.Calibration.Step
import kotlin.math.abs

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }
val rnd = java.util.Random(5)

fun still(c: Calibration, n: Int, shake: Float) { repeat(n) { c.feed((rnd.nextGaussian() * shake).toFloat(), (rnd.nextGaussian() * shake).toFloat()) } }
fun sweep(c: Calibration, to: Float) { for (i in 0..50) c.feed(to * i / 50f, to * i / 50f) }

fun main() {
    // A calm hand and a comfortable 70 degree turn each way.
    run {
        val c = Calibration(false)
        check(!c.next(), "needs still samples first")
        still(c, 100, 0.4f); check(c.next() && c.step == Step.LEFT, "center -> left")
        check(!c.next(), "no left turn yet")
        sweep(c, -70f); check(c.next() && c.step == Step.RIGHT, "left -> right")
        sweep(c, 72f); check(c.next() && c.step == Step.DONE, "right -> done")
        val r = c.result()
        check(abs(r.range - 60f) <= 1f, "range ~85% of the smaller turn: ${r.range}")
        check(r.pitchRange == null, "no pitch in car mode")
        check(r.deadzone in 0.01f..0.04f, "dead zone from calm hand: ${r.deadzone}")
        check(r.jitterDeg in 0.2f..0.9f, "jitter measured: ${r.jitterDeg}")
    }
    // A shaky hand gets a bigger dead zone; it is capped at 15%.
    run {
        fun dz(shake: Float): Float { val c = Calibration(false); still(c, 200, shake); c.next(); sweep(c, -60f); c.next(); sweep(c, 60f); c.next(); return c.result().deadzone }
        check(dz(0.1f) < dz(1.0f) && dz(1.0f) < dz(3.0f), "dead zone grows with shake")
        check(dz(30f) == 0.15f, "dead zone capped: ${dz(30f)}")
    }
    // Asymmetric turns use the smaller side; a tiny range is lifted to the minimum, a huge one capped.
    run {
        val c = Calibration(false); still(c, 100, 0.3f); c.next(); sweep(c, -90f); c.next(); sweep(c, 40f); c.next()
        check(abs(c.result().range - 34f) <= 1f, "smaller side wins: ${c.result().range}")
        val d = Calibration(false); still(d, 100, 0.3f); d.next(); sweep(d, -16f); d.next(); sweep(d, 16f); d.next()
        check(d.result().range == 20f, "minimum range")
        val e = Calibration(false); still(e, 100, 0.3f); e.next(); sweep(e, -300f); e.next(); sweep(e, 300f); e.next()
        check(e.result().range == 180f, "maximum range")
    }
    // A turn that is too small is refused (the step stays).
    run {
        val c = Calibration(false); still(c, 100, 0.3f); c.next(); sweep(c, -10f)
        check(!c.next() && c.step == Step.LEFT, "10 degrees is not a turn")
    }
    // Plane: pitch steps, and bank / pitch are measured separately.
    run {
        val c = Calibration(true); still(c, 100, 0.3f); c.next()
        sweep(c, -50f); c.next(); sweep(c, 50f); check(c.next() && c.step == Step.FORWARD, "plane goes on to pitch")
        for (i in 0..50) c.feed(0f, 30f * i / 50f); c.next()
        for (i in 0..50) c.feed(0f, -40f * i / 50f); check(c.next() && c.step == Step.DONE, "pitch done")
        val r = c.result()
        check(abs(r.range - 42f) <= 1f && abs(r.pitchRange!! - 26f) <= 1f, "plane ranges ${r.range} / ${r.pitchRange}")
    }
    // The shake estimate ignores a single outlier (the user nudging the phone while it measures).
    run {
        val c = Calibration(false); still(c, 100, 0.3f); c.feed(25f, 0f)
        check(Calibration.jitter(listOf(0f, 0.1f, -0.1f, 0.2f, 0f, 30f, 0.1f, -0.2f, 0f, 0.1f)) < 0.5f, "outlier ignored")
    }
    println(if (failed == 0) "ALL PASSED" else "$failed FAILED"); if (failed != 0) System.exit(1)
}
