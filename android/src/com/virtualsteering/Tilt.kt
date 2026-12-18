package com.virtualsteering

import android.content.Context
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.view.Surface
import android.view.WindowManager
import kotlin.math.abs

/**
 * Reads how the phone is held.
 *  - wheel angle: rotation around the screen's normal, like turning a steering wheel / yoke (+ = clockwise/right)
 *  - pitch angle: top edge tilted away from you (+) or toward you (-)
 *  - in plane mode both come from [PlaneAttitude] instead, which suits a yoke held leaning back
 *
 * Source: Android's gyro + accelerometer fusion (game rotation vector) at 200 Hz, which reacts as fast as the gyro
 * and doesn't drift with the compass. Falls back to the gravity sensor, then the raw accelerometer.
 * A One-Euro filter then removes hand jitter while barely delaying fast moves.
 */
class Tilt(private val context: Context) : SensorEventListener {
    @Volatile var wheelDeg = 0f; private set
    @Volatile var pitchDeg = 0f; private set
    /**
     * Drift compensation: when the wheel rests near center and barely moves for a while, the neutral point creeps
     * toward where the phone actually is (max 0.25°/s). It never moves while you're steering.
     */
    @Volatile var driftComp = true
    /** Degrees the neutral point has been corrected so far (shown in the Steering Lab). */
    @Volatile var driftOffset = 0f; private set
    @Volatile var rawWheelDeg = 0f; private set
    @Volatile var rawPitchDeg = 0f; private set
    /** Unfiltered angles measured from the centered hold (used by calibration and the Steering Lab). */
    @Volatile var rawCenteredWheel = 0f; private set
    @Volatile var rawCenteredPitch = 0f; private set
    @Volatile var rateDps = 0f; private set      // how fast the wheel is turning, deg/s
    @Volatile var updatesPerSec = 0; private set
    /** Plane mode: aircraft bank / pitch instead of the steering wheel angle. Needs the gyro fusion sensor. */
    @Volatile var plane = false
        set(v) { if (field != v) { field = v; attitude.center(); wheelFilter.reset(); pitchFilter.reset() } }
    private val attitude = PlaneAttitude()
    private val m = DoubleArray(9)
    @Volatile private var planeCenter = false
    private var displayRot = Surface.ROTATION_90
    private var rotationKnown = false
    private var restSince = 0L
    private var lastT = 0L
    private var lastWheel = 0f
    private var count = 0
    private var countStart = 0L

    /** 0 = rawest, 1 = smoothest. */
    @Volatile var smoothing = 0.35f
        set(v) { field = v; configureFilters() }

    private val sm = context.getSystemService(Context.SENSOR_SERVICE) as SensorManager
    private val rotation = sm.getDefaultSensor(Sensor.TYPE_GAME_ROTATION_VECTOR)
    private val gravity = sm.getDefaultSensor(Sensor.TYPE_GRAVITY)
    private val accel = sm.getDefaultSensor(Sensor.TYPE_ACCELEROMETER)
    private val sensor = rotation ?: gravity ?: accel
    val sensorName: String get() = when (sensor) { rotation -> "gyro fusion"; gravity -> "gravity"; else -> "accelerometer" }

    private val g = FloatArray(3)
    private val accelFilter = Array(3) { TimeLowPass(0.08) }
    private val r = FloatArray(9)
    private var rawWheel = 0f
    private var rawPitch = 0f
    private var centerWheel = 0f
    private var centerPitch = 0f
    private val wheelFilter = OneEuro()
    private val pitchFilter = OneEuro()

    init { configureFilters() }

    private fun configureFilters() {
        // More smoothing = lower cutoff for slow movement. beta keeps fast moves crisp.
        val minCutoff = 6.0 - 5.6 * smoothing.coerceIn(0f, 1f)   // 6 Hz .. 0.4 Hz
        for (f in arrayOf(wheelFilter, pitchFilter)) { f.minCutoff = minCutoff; f.beta = 0.04 }   // higher beta: less lag on quick turns
    }

    fun start() {
        wheelFilter.reset(); pitchFilter.reset()
        for (f in accelFilter) f.reset()
        // After a pause the old timestamps and rest timer mean nothing; the first new sample must not look like a jump.
        lastT = 0L; restSince = 0L; rateDps = 0f; count = 0
        refreshRotation()
        sm.registerListener(this, sensor, SensorManager.SENSOR_DELAY_FASTEST)   // as fast as the phone allows
    }

    fun stop() = sm.unregisterListener(this)

    /** Makes the current position the neutral one. */
    fun center() {
        centerWheel = rawWheel
        centerPitch = rawPitch
        planeCenter = true   // taken by the sensor thread with its next reading
        driftOffset = 0f
        restSince = 0L
        wheelFilter.reset(); pitchFilter.reset()
    }

    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) {}

    override fun onSensorChanged(e: SensorEvent) {
        when (e.sensor.type) {
            Sensor.TYPE_GAME_ROTATION_VECTOR -> {
                // World "up" expressed in phone coordinates = third row of the rotation matrix.
                SensorManager.getRotationMatrixFromVector(r, e.values)
                g[0] = r[6]; g[1] = r[7]; g[2] = r[8]
            }
            Sensor.TYPE_GRAVITY -> System.arraycopy(e.values, 0, g, 0, 3)
            // raw accelerometer: low-pass by elapsed time (about 80 ms), so 50 Hz and 200 Hz phones behave the same
            else -> for (i in 0..2) g[i] = accelFilter[i].step(g[i], e.values[i], e.timestamp)
        }
        // Phone axes -> screen axes for the current landscape direction.
        val rot = displayRot
        val sx = TiltMath.screenX(g[0], g[1], rot)
        val sy = TiltMath.screenY(g[0], g[1], rot)
        rawWheel = TiltMath.wheelDeg(sx, sy)
        rawPitch = TiltMath.pitchDeg(sx, sy, g[2])

        rawWheelDeg = rawWheel
        rawPitchDeg = rawPitch
        val t = e.timestamp
        if (plane && e.sensor.type == Sensor.TYPE_GAME_ROTATION_VECTOR) {
            // Same axis swap as above, for the whole orientation.
            for (i in 0..2) {
                val a = r[i * 3].toDouble(); val b = r[i * 3 + 1].toDouble()
                m[i * 3] = when (rot) { Surface.ROTATION_90 -> -b; Surface.ROTATION_180 -> -a; Surface.ROTATION_270 -> b; else -> a }
                m[i * 3 + 1] = when (rot) { Surface.ROTATION_90 -> a; Surface.ROTATION_180 -> -b; Surface.ROTATION_270 -> -a; else -> b }
                m[i * 3 + 2] = r[i * 3 + 2].toDouble()
            }
            if (planeCenter) { planeCenter = false; attitude.center() }
            attitude.update(m, if (lastT == 0L) 0.005 else ((t - lastT) / 1e9).coerceIn(1e-4, 0.1))
            lastT = t
            rawCenteredWheel = attitude.bankDeg; rawCenteredPitch = attitude.pitchDeg
            wheelDeg = wheelFilter.filter(attitude.bankDeg.toDouble(), t).toFloat()
            pitchDeg = pitchFilter.filter(attitude.pitchDeg.toDouble(), t).toFloat()
            lastWheel = wheelDeg
            countUpdate(t)
            return
        }
        rawCenteredWheel = wrap(rawWheel - centerWheel); rawCenteredPitch = rawPitch - centerPitch
        val w = wheelFilter.filterAngle(wrap(rawWheel - centerWheel).toDouble(), e.timestamp).toFloat()
        if (lastT != 0L) {
            val dt = ((t - lastT) / 1e9f).coerceIn(1e-4f, 0.1f)
            rateDps = rateDps * 0.9f + 0.1f * abs(wrap(w - lastWheel)) / dt
            // Drift: only when truly at rest (within 1.5° of center, nearly still for 3 s), so a held gentle
            // turn is never pulled back to center. Corrects at most 0.25°/s.
            if (driftComp && abs(w) < 1.5f && rateDps < 0.8f) {
                if (restSince == 0L) restSince = t
                if (t - restSince > 3_000_000_000L) {
                    val step = (w).coerceIn(-0.25f * dt, 0.25f * dt)
                    centerWheel = wrap(centerWheel + step)
                    driftOffset += step
                }
            } else restSince = 0L
        }
        lastT = t
        lastWheel = w
        countUpdate(t)
        wheelDeg = w
        pitchDeg = pitchFilter.filter((rawPitch - centerPitch).toDouble(), e.timestamp).toFloat()
    }

    private fun countUpdate(t: Long) {
        if (++count >= 50) { refreshRotation(); updatesPerSec = (count * 1e9 / (t - countStart).coerceAtLeast(1)).toInt(); count = 0; countStart = t }
    }

    /** Landscape direction; re-read a few times a second so flipping the phone over is picked up. */
    private fun refreshRotation() {
        @Suppress("DEPRECATION")
        val now = (context.getSystemService(Context.WINDOW_SERVICE) as WindowManager).defaultDisplay.rotation
        // Flipping the phone to the other landscape turns the measured angle by 180°: take the new hold as neutral
        // instead of sending a full-lock steering jump.
        if (now != displayRot && rotationKnown) center()
        displayRot = now
        rotationKnown = true
    }

    private fun wrap(d: Float) = TiltMath.wrap(d)
}
