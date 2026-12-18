package com.virtualsteering

import android.app.Activity
import android.app.AlertDialog
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.widget.ArrayAdapter
import android.widget.CheckBox
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.SeekBar
import android.widget.Spinner
import android.widget.TextView
import android.widget.Toast
import android.widget.AdapterView
import android.view.View
import android.widget.Button

/** Dialogs of the custom action builder: list, create, edit, duplicate, delete, share. Positions are set in the layout editor afterwards. */
object ActionDialogs {
    private fun toast(a: Activity, s: String) = Toast.makeText(a, s, Toast.LENGTH_LONG).show()
    private val behaviorNames = listOf("Hold: pressed while your finger is down", "Tap: one short press when you lift", "Toggle: on / off with each tap",
        "Long press: tap sends one button, a long press sends another")

    private fun summary(x: Action): String {
        val b = when (x.behavior) { Behavior.HOLD -> "hold"; Behavior.TAP -> "tap"; Behavior.TOGGLE -> "toggle"; Behavior.LONG -> "long press" }
        val modes = listOf("car", "plane", "shooter").filterIndexed { i, _ -> x.inMode(i) }.joinToString("/")
        return "${x.name}${if (!x.enabled) " (hidden)" else ""}   $b: ${ActionTargets.describe(x.bit)}" +
            (if (x.behavior == Behavior.LONG) ", long: ${ActionTargets.describe(x.longBit)}" else "") + "   [$modes]"
    }

    fun manage(a: Activity, s: Settings, onChanged: () -> Unit) {
        val repo = s.actions()
        val list = repo.list()
        val labels = list.map { summary(it) }.toTypedArray()
        val b = AlertDialog.Builder(a).setTitle("Custom actions")
            .setNegativeButton("Close", null)
            .setPositiveButton("New action…") { _, _ ->
                val n = list.size
                edit(a, s, Action("", "ACTION", Behavior.HOLD, Protocol.A, x = (0.40f + 0.03f * (n % 6)), y = (0.45f + 0.03f * (n % 6))), true) { saved -> if (repo.add(saved) == null) toast(a, "You already have ${ActionLimits.MAX_ACTIONS} actions."); onChanged(); manage(a, s, onChanged) }
            }
            .setNeutralButton("Import…") { _, _ ->
                val cm = a.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
                val text = cm.primaryClip?.takeIf { it.itemCount > 0 }?.getItemAt(0)?.text?.toString() ?: ""
                val n = repo.import(text)
                toast(a, if (n == null) "The clipboard has no custom actions." else "Added $n action(s). Check their targets before playing.")
                onChanged(); manage(a, s, onChanged)
            }
        if (list.isEmpty()) b.setMessage("Make buttons that are not in the standard set: a toggle for the lights, a long press that does something else, or a combination of buttons.\n\n" +
            "Each action sends Xbox buttons. In keyboard or mouse mode the PC turns them into the keys and mouse buttons set in Studio.\n\nNothing here yet.")
        else b.setItems(labels) { _, i -> item(a, s, list[i], onChanged) }
        b.show()
    }

    private fun item(a: Activity, s: Settings, x: Action, onChanged: () -> Unit) {
        val repo = s.actions()
        val acts = ArrayList<Pair<String, () -> Unit>>()
        acts += "Edit…" to { edit(a, s, x, false) { repo.update(it); onChanged(); manage(a, s, onChanged) } }
        acts += (if (x.enabled) "Hide from the screen" else "Show on the screen") to { repo.update(x.copy(enabled = !x.enabled)); onChanged(); manage(a, s, onChanged) }
        acts += "Duplicate" to { if (repo.duplicate(x.id) == null) toast(a, "Too many actions"); onChanged(); manage(a, s, onChanged) }
        acts += "Copy to clipboard (share)" to {
            (a.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager).setPrimaryClip(ClipData.newPlainText("Virtual Steering actions", ActionJson.encodeAll(listOf(x))))
            toast(a, "Copied")
        }
        acts += "Delete…" to {
            AlertDialog.Builder(a).setTitle("Delete \"${x.name}\"?").setMessage("This cannot be undone.")
                .setPositiveButton("Delete") { _, _ -> repo.remove(x.id); onChanged(); manage(a, s, onChanged) }.setNegativeButton("Cancel", null).show()
        }
        AlertDialog.Builder(a).setTitle(x.name).setItems(acts.map { it.first }.toTypedArray()) { _, i -> acts[i].second() }.setNegativeButton("Back") { _, _ -> manage(a, s, onChanged) }.show()
    }

    /** Pick Xbox buttons (several = pressed together). */
    private fun pickBits(a: Activity, title: String, bits: Int, allowNone: Boolean, done: (Int) -> Unit) {
        val checked = BooleanArray(ActionTargets.names.size) { bits and (1 shl it) != 0 }
        AlertDialog.Builder(a).setTitle(title)
            .setMultiChoiceItems(ActionTargets.names.toTypedArray(), checked) { _, i, on -> checked[i] = on }
            .setPositiveButton("OK") { _, _ ->
                var r = 0; checked.forEachIndexed { i, on -> if (on) r = r or (1 shl i) }
                if (r == 0 && !allowNone) toast(a, "Pick at least one button.") else done(r)
            }.setNegativeButton("Cancel", null).show()
    }

    private fun edit(a: Activity, s: Settings, start: Action, isNew: Boolean, save: (Action) -> Unit) {
        var cur = start
        val col = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(48, 24, 48, 0) }
        val name = EditText(a).apply { setSingleLine(); setText(cur.name); hint = "Name on the button"; if (isNew) selectAll() }
        col.addView(name)
        val behavior = Spinner(a).apply { adapter = ArrayAdapter(a, android.R.layout.simple_spinner_dropdown_item, behaviorNames); setSelection(cur.behavior.ordinal) }
        col.addView(TextView(a).apply { text = "Behavior"; setPadding(0, 24, 0, 0) }); col.addView(behavior)
        val sends = Button(a); val longSends = Button(a); val longTime = TextView(a); val longBar = SeekBar(a).apply { max = ActionLimits.MAX_LONG_MS - ActionLimits.MIN_LONG_MS; progress = cur.longMs - ActionLimits.MIN_LONG_MS }
        val conflict = TextView(a).apply { textSize = 13f; setTextColor(0xFFFFAA36.toInt()) }
        fun refresh() {
            sends.text = "Sends: " + ActionTargets.describe(cur.bit) + "   (tap to change)"
            longSends.text = "Long press sends: " + ActionTargets.describe(cur.longBit) + "   (tap to change)"
            val long = cur.behavior == Behavior.LONG
            longSends.visibility = if (long) View.VISIBLE else View.GONE; longBar.visibility = longSends.visibility; longTime.visibility = longSends.visibility
            longTime.text = "Long press after ${cur.longMs} ms"
            val others = Layouts.buttons(s.mode).filter { s.buttonShown(it) && s.buttonBit(it) and (cur.bit or cur.longBit) != 0 }.map { s.buttonLabel(it) }
            conflict.text = if (others.isEmpty()) "" else "Same Xbox button as: ${others.joinToString(", ")}. Both would press it."
        }
        sends.setOnClickListener { pickBits(a, "Sends (several = pressed together)", cur.bit, false) { cur = cur.copy(bit = it); refresh() } }
        longSends.setOnClickListener { pickBits(a, "Long press sends", cur.longBit, false) { cur = cur.copy(longBit = it); refresh() } }
        behavior.onItemSelectedListener = object : AdapterView.OnItemSelectedListener {
            override fun onItemSelected(p: AdapterView<*>?, v: View?, pos: Int, id: Long) { cur = cur.copy(behavior = Behavior.values()[pos]); refresh() }
            override fun onNothingSelected(p: AdapterView<*>?) {}
        }
        longBar.setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
            override fun onProgressChanged(sb: SeekBar?, v: Int, user: Boolean) { cur = cur.copy(longMs = v + ActionLimits.MIN_LONG_MS); refresh() }
            override fun onStartTrackingTouch(sb: SeekBar?) {}
            override fun onStopTrackingTouch(sb: SeekBar?) {}
        })
        col.addView(sends); col.addView(longSends); col.addView(longTime); col.addView(longBar); col.addView(conflict)
        col.addView(TextView(a).apply {
            text = "On a PC set to keyboard or mouse mode, each Xbox button becomes the key or mouse button you chose for it in Studio."; textSize = 12f; setPadding(0, 8, 0, 0) })
        fun slider(title: String, min: Int, max: Int, v: Int, unit: String, set: (Int) -> Unit) {
            val t = TextView(a).apply { setPadding(0, 20, 0, 0) }
            fun show(x: Int) { t.text = "$title: $x$unit" }
            show(v); col.addView(t)
            col.addView(SeekBar(a).apply { this.max = max - min; progress = v - min
                setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                    override fun onProgressChanged(sb: SeekBar?, p: Int, user: Boolean) { show(p + min); set(p + min) }
                    override fun onStartTrackingTouch(sb: SeekBar?) {}; override fun onStopTrackingTouch(sb: SeekBar?) {} }) })
        }
        slider("Width", 5, 40, (cur.w * 100).toInt(), "% of the screen") { cur = cur.copy(w = it / 100f, x = cur.x.coerceAtMost(1f - it / 100f)) }
        slider("Height", 5, 40, (cur.h * 100).toInt(), "% of the screen") { cur = cur.copy(h = it / 100f, y = cur.y.coerceAtMost(1f - it / 100f)) }
        slider("Opacity", 20, 100, (cur.opacity * 100).toInt(), "%") { cur = cur.copy(opacity = it / 100f) }
        val shape = Spinner(a).apply { adapter = ArrayAdapter(a, android.R.layout.simple_spinner_dropdown_item, listOf("Rounded rectangle", "Square block")); setSelection(cur.shape.ordinal)
            onItemSelectedListener = object : AdapterView.OnItemSelectedListener {
                override fun onItemSelected(p: AdapterView<*>?, v: View?, pos: Int, id: Long) { cur = cur.copy(shape = Shape.values()[pos]) }
                override fun onNothingSelected(p: AdapterView<*>?) {} } }
        col.addView(TextView(a).apply { text = "Shape"; setPadding(0, 20, 0, 0) }); col.addView(shape)
        col.addView(TextView(a).apply { text = "Show in"; setPadding(0, 20, 0, 0) })
        val row = LinearLayout(a).apply { orientation = LinearLayout.HORIZONTAL }
        listOf("Car", "Plane", "Shooter").forEachIndexed { i, n ->
            row.addView(CheckBox(a).apply { text = n; isChecked = cur.inMode(i)
                setOnCheckedChangeListener { _, on -> cur = cur.copy(modes = if (on) cur.modes or (1 shl i) else cur.modes and (1 shl i).inv()) } }) }
        col.addView(row)
        col.addView(TextView(a).apply { text = "Move and resize it afterwards: Settings > Customize layout > Edit on screen."; textSize = 12f; setPadding(0, 16, 0, 0) })
        refresh()
        AlertDialog.Builder(a).setTitle(if (isNew) "New action" else "Edit action").setView(ScrollView(a).apply { addView(col) })
            .setPositiveButton("Save") { _, _ ->
                val n = name.text.toString().trim().ifEmpty { "ACTION" }.take(ActionLimits.MAX_NAME)
                val fixed = cur.copy(name = n, modes = if (cur.modes and ActionLimits.ALL_MODES == 0) ActionLimits.ALL_MODES else cur.modes,
                    behavior = if (cur.behavior == Behavior.LONG && cur.longBit == 0) Behavior.TAP else cur.behavior)
                if (cur.behavior == Behavior.LONG && cur.longBit == 0) toast(a, "No long-press button chosen: saved as a plain tap.")
                save(fixed)
            }.setNegativeButton("Cancel", null).show()
    }
}
