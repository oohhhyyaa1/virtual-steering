// tools\kotlinc\bin\kotlinc android\src\com\virtualsteering\{JsonLite,HeadPoseMath}.kt android\test\HeadPoseTest.kt -include-runtime -nowarn -d x.jar
import com.virtualsteering.*
import kotlin.math.*

var failed = 0
fun check(ok: Boolean, what: String) { if (!ok) { failed++; println("FAIL $what") } }
fun near(a: Double, b: Double, t: Double = 1e-6) = abs(a - b) <= t
fun rx(a: Double) = doubleArrayOf(1.0, 0.0, 0.0, 0.0, cos(a), -sin(a), 0.0, sin(a), cos(a))
fun ry(a: Double) = doubleArrayOf(cos(a), 0.0, sin(a), 0.0, 1.0, 0.0, -sin(a), 0.0, cos(a))
fun rz(a: Double) = doubleArrayOf(cos(a), -sin(a), 0.0, sin(a), cos(a), 0.0, 0.0, 0.0, 1.0)
fun mul(a: DoubleArray, b: DoubleArray): DoubleArray { val o = DoubleArray(9); for (i in 0..2) for (j in 0..2) { var s = 0.0; for (k in 0..2) s += a[i * 3 + k] * b[k * 3 + j]; o[i * 3 + j] = s }; return o }
fun rad(d: Double) = d * PI / 180

fun main() {
    // some arbitrary hold of the phone: the result must not depend on it
    val holds = listOf(doubleArrayOf(1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0), mul(rz(0.7), mul(rx(1.1), ry(-0.4))), mul(ry(2.5), rx(-0.3)))
    for (hold in holds) {
        for (mount in listOf(HeadPoseMath.MOUNT_FACING_USER, HeadPoseMath.MOUNT_FACING_WORLD)) {
            val sign = if (mount == HeadPoseMath.MOUNT_FACING_USER) 1.0 else -1.0       // facing the world: the head's right is the device's -x, back is -z
            fun e(turn: DoubleArray) = HeadPoseMath.euler(HeadPoseMath.toHead(HeadPoseMath.relative(hold, mul(hold, turn)), mount))
            check(e(rx(0.0)).all { near(it, 0.0) }, "no turn gives zero")
            for (deg in listOf(-60.0, -20.0, 5.0, 45.0)) {
                val y = e(ry(rad(deg))); check(near(y[0], deg, 1e-6) && near(y[1], 0.0) && near(y[2], 0.0), "yaw $deg mount $mount: ${y.toList()}")
                val p = e(rx(rad(deg))); check(near(p[1], sign * deg, 1e-6) && near(p[0], 0.0, 1e-6) && near(p[2], 0.0, 1e-6), "pitch $deg mount $mount: ${p.toList()}")
                val r = e(rz(rad(deg))); check(near(r[2], sign * deg, 1e-6) && near(r[0], 0.0, 1e-6) && near(r[1], 0.0, 1e-6), "roll $deg mount $mount: ${r.toList()}")
            }
        }
    }
    // combined turn: yaw 30, pitch -20, roll 10 applied in the order the head frame uses
    run { val r = mul(ry(rad(30.0)), mul(rx(rad(-20.0)), rz(rad(10.0)))); val e = HeadPoseMath.euler(r); check(near(e[0], 30.0, 1e-6) && near(e[1], -20.0, 1e-6) && near(e[2], 10.0, 1e-6), "combined ${e.toList()}") }
    // straight up: no NaN, no wild flip
    run { val e = HeadPoseMath.euler(rx(rad(90.0))); check(e.all { it.isFinite() } && near(e[1], 90.0, 1e-3), "gimbal ${e.toList()}") }
    run { val e = HeadPoseMath.euler(mul(ry(rad(40.0)), rx(rad(90.0)))); check(e.all { it.isFinite() } && abs(e[1]) > 89.9, "gimbal with yaw ${e.toList()}") }

    // the pipeline: centre at the first sample, dead zone starts from 0, gain, invert, limits
    run {
        val p = HeadPose(HeadConfig(smoothingMs = 0, deadZoneDeg = 1f, mount = HeadPoseMath.MOUNT_FACING_USER)); val hold = holds[1]
        var t = 0L
        val s0 = p.update(hold, t)!!; check(s0.yaw == 0f && s0.pitch == 0f && s0.roll == 0f, "the first sample is the centre")
        t += 10_000_000; var s = p.update(mul(hold, ry(rad(0.8))), t)!!; check(s.yaw == 0f, "inside the dead zone")
        t += 10_000_000; s = p.update(mul(hold, ry(rad(11.0))), t)!!; check(near(s.yaw.toDouble(), 10.0, 1e-3), "dead zone is subtracted: ${s.yaw}")
        p.cfg.gainYaw = 2f; t += 10_000_000; s = p.update(mul(hold, ry(rad(11.0))), t)!!; check(near(s.yaw.toDouble(), 20.0, 1e-3), "gain")
        p.cfg.invertYaw = true; t += 10_000_000; s = p.update(mul(hold, ry(rad(11.0))), t)!!; check(near(s.yaw.toDouble(), -20.0, 1e-3), "invert")
        p.cfg.invertYaw = false; p.cfg.maxYawDeg = 30f; p.cfg.gainYaw = 4f; t += 10_000_000; s = p.update(mul(hold, ry(rad(60.0))), t)!!; check(s.yaw == 30f, "limited to the maximum")
        // recentre: the current pose becomes zero
        p.recenter(); t += 10_000_000; s = p.update(mul(hold, ry(rad(60.0))), t)!!; check(s.yaw == 0f, "recentred")
        t += 10_000_000; s = p.update(mul(hold, mul(ry(rad(60.0)), ry(rad(-15.0)))), t)!!; check(s.yaw < 0f, "turning back is negative from the new centre")
    }
    // smoothing is real time: the same step reaches the same value after the same time at 25 Hz and at 200 Hz
    fun settle(hz: Int): Float {
        val p = HeadPose(HeadConfig(smoothingMs = 80, deadZoneDeg = 0f)); val hold = holds[0]
        p.update(hold, 0); var t = 0L; var last = 0f; val step = 1_000_000_000L / hz
        while (t < 160_000_000L) { t += step; last = p.update(mul(hold, ry(rad(20.0))), t)!!.yaw }
        return last
    }
    check(abs(settle(25) - settle(200)) < 2.5f && settle(200) in 12f..19f, "smoothing does not depend on the sensor rate: ${settle(25)} ${settle(200)}")
    // smoothing never sweeps through the wrap
    run { val p = HeadPose(HeadConfig(smoothingMs = 200, deadZoneDeg = 0f, maxYawDeg = 180f)); p.update(holds[0], 0); var t = 0L; repeat(150) { t += 10_000_000; p.update(mul(holds[0], ry(rad(170.0))), t) }; val before = p.update(mul(holds[0], ry(rad(170.0))), t + 10_000_000)!!.yaw; check(before > 160f, "settled near 170: $before"); val s = p.update(mul(holds[0], ry(rad(-170.0))), t + 20_000_000)!!; check(s.yaw < -160f, "across the wrap the output jumps, it does not sweep through 0: ${s.yaw}") }
    // garbage in -> tracking lost (null), state kept
    run {
        val p = HeadPose(HeadConfig(smoothingMs = 0)); p.update(holds[0], 0)
        check(p.update(doubleArrayOf(Double.NaN, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0), 1) == null, "NaN matrix")
        check(p.update(DoubleArray(9), 2) == null && p.update(doubleArrayOf(1.0), 3) == null && p.update(DoubleArray(9) { 5.0 }, 4) == null, "zero, short and non-rotation matrices")
        check(p.update(holds[0], 5) != null, "recovers")
    }
    // config: round trip, clamps, garbage, off by default
    run {
        check(!HeadConfig().enabled && !HeadConfig.fromJson(null).enabled && !HeadConfig.fromJson("{{").enabled, "off by default")
        val c = HeadConfig(enabled = true, mount = 1, gainYaw = 2f, invertPitch = true, smoothingMs = 90); val r = HeadConfig.fromJson(c.toJson())
        check(r.enabled && r.mount == 1 && r.gainYaw == 2f && r.invertPitch && r.smoothingMs == 90, "round trip")
        val bad = HeadConfig.fromJson("""{"gainYaw":900,"smoothingMs":-5,"mount":7,"deadZoneDeg":99,"maxYawDeg":1,"enabled":"yes"}""")
        check(bad.gainYaw == 4f && bad.smoothingMs == 0 && bad.mount == 0 && bad.deadZoneDeg == 5f && bad.maxYawDeg == 10f && !bad.enabled, "clamped")
    }
    if (failed > 0) { println("$failed FAILED"); System.exit(1) }
    println("ALL PASSED")
}
