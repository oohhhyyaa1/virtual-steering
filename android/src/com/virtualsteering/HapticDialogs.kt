package com.virtualsteering

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.os.Build
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.text.InputType
import android.view.View
import android.widget.ArrayAdapter
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.SeekBar
import android.widget.Spinner
import android.widget.AdapterView
import android.widget.TextView
import android.widget.Toast

/**
 * Where the user designs their own vibration patterns and picks which event plays which (model and rules: CustomHaptics.kt).
 * Android controls only duration and amplitude of a vibration, not its frequency, and phones without amplitude control play every
 * segment above 0 at full strength; the dialogs say so.
 */
object HapticDialogs {
    private fun vib(a: Context): Vibrator? =
        if (Build.VERSION.SDK_INT >= 31) (a.getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as? VibratorManager)?.defaultVibrator
        else @Suppress("DEPRECATION") (a.getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator)

    /** Plays a wave once at [strength] (0..255) so the user can feel it before saving. */
    fun preview(a: Context, w: HapticPlan.Wave, strength: Int = 200) {
        val v = vib(a) ?: return
        if (v.hasAmplitudeControl()) v.vibrate(VibrationEffect.createWaveform(w.timings, IntArray(w.share.size) { i -> if (w.share[i] <= 0f) 0 else (strength * w.share[i]).toInt().coerceIn(1, 255) }, -1))
        else v.vibrate(VibrationEffect.createWaveform(w.timings, -1))
    }

    private fun capabilityNote(a: Context) = if (vib(a)?.hasAmplitudeControl() == true) "This phone can vary the strength of each segment."
        else "This phone cannot vary vibration strength: every segment above 0 plays at full strength."

    /** Which pattern each event uses. */
    fun assign(a: Activity, s: Settings) {
        val store = s.haptics(); var h = store.load()
        val col = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(40, 20, 40, 20) }
        col.addView(TextView(a).apply { text = "Pick a vibration pattern for each game event, or keep the built-in one. This only changes how this phone vibrates: your PC and the game stay as they are. ${capabilityNote(a)} Android cannot change the frequency of a vibration." })
        fun fill() {
            while (col.childCount > 1) col.removeViewAt(1)
            val names = listOf("Built-in") + h.patterns.map { it.name }
            for (e in HapticEvents.all) {
                col.addView(TextView(a).apply { text = e.label; setPadding(0, 24, 0, 0) })
                val row = LinearLayout(a).apply { orientation = LinearLayout.HORIZONTAL }
                val sp = Spinner(a).apply {
                    adapter = ArrayAdapter(a, android.R.layout.simple_spinner_dropdown_item, names)
                    setSelection(h.patterns.indexOfFirst { it.id == h.assignedTo(e.pattern) } + 1)
                    onItemSelectedListener = object : AdapterView.OnItemSelectedListener {
                        override fun onItemSelected(p: AdapterView<*>?, v: View?, pos: Int, id: Long) {
                            val want = if (pos == 0) null else h.patterns[pos - 1].id
                            if (want != h.assignedTo(e.pattern)) { h.assign(e.pattern, want); store.save(h) }
                        }
                        override fun onNothingSelected(p: AdapterView<*>?) {}
                    }
                }
                row.addView(sp, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f))
                row.addView(Button(a).apply { text = "Feel it"; setOnClickListener { preview(a, h.assignedTo(e.pattern)?.let { id -> h.get(id)?.toWave() } ?: HapticPlan.builtIn(e.pattern)) } })
                col.addView(row)
            }
            col.addView(Button(a).apply { text = "My patterns: create and edit"; setOnClickListener { patterns(a, s) { h = store.load(); fill() } } })
        }
        fill()
        AlertDialog.Builder(a).setTitle("Vibration patterns").setView(ScrollView(a).apply { addView(col) }).setPositiveButton("Done", null).show()
    }

    private fun patterns(a: Activity, s: Settings, onChanged: () -> Unit) {
        val store = s.haptics(); val h = store.load()
        val items = h.patterns.map { "${it.name}   (${it.segments.size} segments, ${it.lengthMs} ms)" }.toTypedArray()
        AlertDialog.Builder(a).setTitle("My patterns").setItems(items) { _, i -> pick(a, s, h.patterns[i].id, onChanged) }
            .setPositiveButton("New pattern") { _, _ ->
                val start = CustomHaptics.segmentsOf(HapticPlan.builtIn(HapticPlan.PULSES))
                edit(a, s, null, "New pattern", start) { onChanged() }
            }
            .setNeutralButton("Start from a built-in") { _, _ ->
                AlertDialog.Builder(a).setTitle("Copy which built-in?").setItems(HapticEvents.all.map { it.label }.toTypedArray()) { _, i ->
                    val e = HapticEvents.all[i]; edit(a, s, null, e.label + " copy", CustomHaptics.segmentsOf(HapticPlan.builtIn(e.pattern))) { onChanged() }
                }.show()
            }
            .setNegativeButton("Back") { _, _ -> onChanged() }.show()
    }

    private fun pick(a: Activity, s: Settings, id: String, onChanged: () -> Unit) {
        val store = s.haptics(); val h = store.load(); val p = h.get(id) ?: return
        AlertDialog.Builder(a).setTitle(p.name).setItems(arrayOf("Feel it", "Edit", "Rename", "Duplicate", "Delete")) { _, i ->
            when (i) {
                0 -> { preview(a, p.toWave()); patterns(a, s, onChanged) }
                1 -> edit(a, s, id, p.name, p.segments) { patterns(a, s, onChanged) }
                2 -> {
                    val et = EditText(a).apply { setText(p.name); setSelection(p.name.length) }
                    AlertDialog.Builder(a).setTitle("Rename").setView(et).setPositiveButton("OK") { _, _ -> h.rename(id, et.text.toString()); store.save(h); HapticPlan.install(h.overrides()); patterns(a, s, onChanged) }.setNegativeButton("Cancel") { _, _ -> patterns(a, s, onChanged) }.show()
                }
                3 -> { if (h.duplicate(id) == null) Toast.makeText(a, "Too many patterns", Toast.LENGTH_SHORT).show(); store.save(h); patterns(a, s, onChanged) }
                else -> AlertDialog.Builder(a).setTitle("Delete ${p.name}?").setMessage("Events that use it go back to their built-in pattern.")
                    .setPositiveButton("Delete") { _, _ -> h.delete(id); store.save(h); HapticPlan.install(h.overrides()); patterns(a, s, onChanged) }.setNegativeButton("Cancel") { _, _ -> patterns(a, s, onChanged) }.show()
            }
        }.show()
    }

    /** The segment editor: one row per segment (how long, how strong; strength 0 is a pause), with a preview. */
    private fun edit(a: Activity, s: Settings, id: String?, name: String, start: List<HapticSegment>, done: () -> Unit) {
        val store = s.haptics(); val h = store.load()
        val dur = ArrayList(start.map { it.durationMs }); val amp = ArrayList(start.map { it.amp })
        val col = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(40, 20, 40, 20) }
        val nameEt = EditText(a).apply { setText(name); hint = "Name"; inputType = InputType.TYPE_CLASS_TEXT }
        val info = TextView(a)
        val rows = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL }
        fun segmentsNow() = dur.indices.map { HapticSegment(dur[it], amp[it]) }
        fun refreshInfo() {
            val ok = CustomHaptics.validate(segmentsNow())
            info.text = "${dur.size} segments, ${dur.sum()} ms of at most ${CustomHaptics.MAX_TOTAL_MS}. " + (if (ok == null) "Not usable yet: it needs at least one segment above 0 and must fit the limits." else capabilityNote(a))
        }
        fun rebuild() {
            rows.removeAllViews()
            for (i in dur.indices) {
                val label = TextView(a); fun show() { label.text = "Segment ${i + 1}: ${dur[i]} ms, " + (if (amp[i] == 0) "pause" else "${amp[i]} %") }; show()
                rows.addView(label)
                rows.addView(SeekBar(a).apply { max = 199; progress = (dur[i] / 10 - 1).coerceIn(0, 199)
                    setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                        override fun onProgressChanged(sb: SeekBar, p: Int, u: Boolean) { if (u) { dur[i] = (p + 1) * 10; show(); refreshInfo() } }
                        override fun onStartTrackingTouch(sb: SeekBar) {}
                        override fun onStopTrackingTouch(sb: SeekBar) {}
                    }) })
                rows.addView(SeekBar(a).apply { max = 100; progress = amp[i]
                    setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                        override fun onProgressChanged(sb: SeekBar, p: Int, u: Boolean) { if (u) { amp[i] = p; show(); refreshInfo() } }
                        override fun onStartTrackingTouch(sb: SeekBar) {}
                        override fun onStopTrackingTouch(sb: SeekBar) {}
                    }) })
            }
            refreshInfo()
        }
        rebuild()
        col.addView(TextView(a).apply { text = "Each segment has a length (top slider, 10 ms steps) and a strength (bottom slider, 0 = a pause)." })
        col.addView(nameEt); col.addView(rows); col.addView(info)
        col.addView(Button(a).apply { text = "Add a segment"; setOnClickListener { if (dur.size < CustomHaptics.MAX_SEGMENTS) { dur.add(40); amp.add(if (dur.size % 2 == 0) 0 else 100); rebuild() } } })
        col.addView(Button(a).apply { text = "Remove the last segment"; setOnClickListener { if (dur.size > 1) { dur.removeAt(dur.size - 1); amp.removeAt(amp.size - 1); rebuild() } } })
        col.addView(Button(a).apply { text = "Feel it"; setOnClickListener { CustomHaptics.validate(segmentsNow())?.let { preview(a, CustomPattern("x", "x", it).toWave()) } ?: Toast.makeText(a, "Not usable yet", Toast.LENGTH_SHORT).show() } })
        AlertDialog.Builder(a).setTitle(if (id == null) "New pattern" else "Edit pattern").setView(ScrollView(a).apply { addView(col) })
            .setPositiveButton("Save") { _, _ ->
                val ok = if (id == null) h.add(nameEt.text.toString(), segmentsNow()) != null else h.update(id, nameEt.text.toString(), segmentsNow())
                if (!ok) Toast.makeText(a, "Not saved: the pattern is not usable", Toast.LENGTH_LONG).show() else { store.save(h); HapticPlan.install(h.overrides()) }
                done()
            }.setNegativeButton("Cancel") { _, _ -> done() }.show()
    }
}

/** Own key; saving also installs the patterns so they take effect at once. */
class HapticStore(private val store: KeyValueStore) {
    fun load(): CustomHaptics = CustomHaptics.fromJson(store.get(KEY))
    fun save(h: CustomHaptics) { store.put(KEY, h.toJson()); HapticPlan.install(h.overrides()) }
    companion object { const val KEY = "haptics.v1" }
}
