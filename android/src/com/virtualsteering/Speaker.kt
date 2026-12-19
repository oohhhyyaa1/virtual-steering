package com.virtualsteering

import android.content.Context
import android.os.Bundle
import android.speech.tts.TextToSpeech
import java.util.Locale

/**
 * Speaks the engineer's lines with Android's own text-to-speech (nothing leaves the phone). Created lazily; if the engine is missing
 * or fails to start, [state] says so and speaking does nothing. Warnings interrupt a running sentence, everything else queues.
 * Call [shutdown] when the screen goes away.
 */
class Speaker(context: Context) {
    @Volatile var state: String = "Starting speech engine"; private set
    @Volatile var ready = false; private set
    private var tts: TextToSpeech? = null
    private var rate = 1f; private var volume = 1f
    private val queue = SpeechQueue()

    init {
        tts = try {
            TextToSpeech(context.applicationContext) { status ->
                if (status != TextToSpeech.SUCCESS) { state = "No speech engine on this phone"; ready = false }
                else {
                    val t = tts
                    val r = t?.setLanguage(Locale.getDefault())
                    if (r == TextToSpeech.LANG_MISSING_DATA || r == TextToSpeech.LANG_NOT_SUPPORTED) t?.setLanguage(Locale.US)
                    ready = t != null; state = if (ready) "Ready" else "No speech engine on this phone"
                    drain()
                }
            }
        } catch (e: Exception) { state = "Speech engine error: ${e.message}"; null }
    }

    fun configure(rate: Float, volume: Float) { this.rate = rate; this.volume = volume }

    fun say(a: Announcement) { queue.add(a); drain(interrupt = a.priority >= Announcement.WARNING) }

    private fun drain(interrupt: Boolean = false) {
        val t = tts ?: return
        if (!ready) return
        if (!interrupt && t.isSpeaking) return                                      // the next line is taken when this one has finished (see poll())
        val a = queue.next() ?: return
        t.setSpeechRate(rate)
        val p = Bundle().apply { putFloat(TextToSpeech.Engine.KEY_PARAM_VOLUME, volume) }
        t.speak(a.text, if (interrupt) TextToSpeech.QUEUE_FLUSH else TextToSpeech.QUEUE_ADD, p, a.key + System.nanoTime())
    }

    /** Call regularly: speaks the next waiting line once the engine is idle. */
    fun poll() = drain()

    fun test() = say(Announcement("test", "Race engineer ready.", Announcement.NORMAL))

    fun shutdown() { queue.clear(); try { tts?.stop(); tts?.shutdown() } catch (_: Exception) {}; tts = null; ready = false }
}
