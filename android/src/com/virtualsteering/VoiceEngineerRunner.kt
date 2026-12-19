package com.virtualsteering

import android.content.Context
import android.os.Handler
import android.os.Looper

/**
 * Connects the race-engineer rules to the speech engine. It polls the latest telemetry 5 times a second on the main looper (cheap:
 * a few comparisons), so speech, the rules and the dashboard can never delay the sender thread that carries controller input.
 */
class VoiceEngineerRunner(private val context: Context, private val settings: Settings, private val telemetry: () -> Telemetry?) {
    private val handler = Handler(Looper.getMainLooper())
    private var speaker: Speaker? = null
    private var engineer: RaceEngineer? = null
    @Volatile private var running = false
    private val tick = object : Runnable {
        override fun run() {
            if (!running) return
            val e = engineer; val s = speaker
            if (e != null && s != null) {
                telemetry()?.let { t -> for (a in e.onFrame(t)) s.say(a) }
                s.poll()
            }
            handler.postDelayed(this, 200)
        }
    }

    fun start() {
        val cfg = settings.voice().load()
        if (!cfg.enabled || running) return
        engineer = RaceEngineer(cfg)
        speaker = Speaker(context).also { it.configure(cfg.rate, cfg.volume) }
        running = true
        handler.postDelayed(tick, 200)
    }

    fun stop() {
        running = false
        handler.removeCallbacks(tick)
        speaker?.shutdown(); speaker = null; engineer = null
    }
}

/** Stores the voice settings of the current game profile (own key, no existing setting touched). */
class VoiceStore(private val store: KeyValueStore, private val key: String) {
    fun load(): VoiceConfig = VoiceConfig.fromJson(store.get(key))
    fun save(c: VoiceConfig) = store.put(key, c.clamped().toJson())
}
