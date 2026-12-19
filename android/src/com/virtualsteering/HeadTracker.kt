package com.virtualsteering

import android.content.Context
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager

/**
 * Reads the phone's game rotation vector on its own listener (it shares nothing with the steering sensors, so head tracking and steering
 * never disturb each other) and keeps the latest pose for the sender thread to pick up. Maths: HeadPoseMath.kt.
 */
class HeadTracker(context: Context, config: HeadConfig) : SensorEventListener {
    private val sm = context.getSystemService(Context.SENSOR_SERVICE) as SensorManager
    private val sensor: Sensor? = sm.getDefaultSensor(Sensor.TYPE_GAME_ROTATION_VECTOR)
    private val pose = HeadPose(config)
    private val rot = FloatArray(9); private val rotD = DoubleArray(9)
    @Volatile private var last: HeadPose.Sample? = null
    @Volatile private var lastAt = 0L

    val available: Boolean get() = sensor != null

    fun start(): Boolean {
        val s = sensor ?: return false
        active = this
        return sm.registerListener(this, s, SensorManager.SENSOR_DELAY_GAME)
    }

    fun stop() { sm.unregisterListener(this); if (active === this) active = null; last = null }

    /** Makes the current head position "straight ahead". */
    fun recenter() { synchronized(pose) { pose.recenter() } }

    /** The latest pose, or null when the sensor has gone quiet for half a second (tracking lost: the PC is told so). */
    fun sample(): HeadPose.Sample? = last?.takeIf { System.nanoTime() - lastAt < 500_000_000L }

    override fun onSensorChanged(e: SensorEvent) {
        SensorManager.getRotationMatrixFromVector(rot, e.values)
        for (i in 0 until 9) rotD[i] = rot[i].toDouble()
        val s = synchronized(pose) { pose.update(rotD, e.timestamp) }
        last = s; if (s != null) lastAt = System.nanoTime()
    }
    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) {}

    companion object {
        /** The running tracker, so the settings dialog and the volume key can recentre it. */
        @Volatile var active: HeadTracker? = null
    }
}

class HeadStore(private val store: KeyValueStore) {
    fun load(): HeadConfig = HeadConfig.fromJson(store.get("head.v1"))
    fun save(c: HeadConfig) = store.put("head.v1", c.clamped().toJson())
}
