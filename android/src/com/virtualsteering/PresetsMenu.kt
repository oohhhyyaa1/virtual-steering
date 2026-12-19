package com.virtualsteering

import android.app.Activity
import android.app.AlertDialog
import android.app.Dialog
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.graphics.Color
import android.text.InputType
import android.view.Gravity
import android.view.ViewGroup
import android.widget.CheckBox
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.RadioButton
import android.widget.RadioGroup
import android.widget.ScrollView
import android.widget.SeekBar
import android.widget.TextView
import android.widget.Toast
import kotlin.math.roundToInt

/**
 * Full-screen presets menu: built-in game presets (editable, with "Restore default"), the user's own presets,
 * save-current, and import/export through the clipboard. [onApplied] runs after a preset was applied.
 */
object PresetsMenu {

    fun open(a: Activity, s: Settings, onApplied: () -> Unit) {
        val dialog = Dialog(a, android.R.style.Theme_Black_NoTitleBar_Fullscreen)
        fun rebuild() { dialog.setContentView(content(a, s, dialog, onApplied) { dialog.dismiss(); open(a, s, onApplied) }) }
        dialog.window?.setWindowAnimations(android.R.style.Animation_Dialog)
        rebuild()
        dialog.show()
    }

    private fun dp(a: Context, v: Float) = Ui.dp(a, v).toInt()

    private fun content(a: Activity, s: Settings, dialog: Dialog, onApplied: () -> Unit, refresh: () -> Unit): ScrollView {
        val pad = dp(a, 20f)
        val col = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(pad * 2, pad, pad * 2, pad) }
        val scroll = ScrollView(a).apply { background = Ui.screenBackground(); addView(col) }

        // header
        val head = LinearLayout(a).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL }
        val titles = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL }
        titles.addView(Ui.text(a, "PRESETS", 22f, Ui.TEXT, bold = true).apply { letterSpacing = 0.08f })
        val active = s.activePreset
        titles.addView(Ui.text(a, if (active.isEmpty()) "No preset applied yet · profile: ${s.profileId}" else "Active: $active · profile: ${s.profileId}", 13f, Ui.ACCENT))
        head.addView(titles, LinearLayout.LayoutParams(0, -2, 1f))
        head.addView(Ui.pill(a, "Close") { dialog.dismiss() })
        col.addView(head)

        // actions
        val actions = LinearLayout(a).apply { orientation = LinearLayout.HORIZONTAL; setPadding(0, dp(a, 14f), 0, 0) }
        fun action(t: String, primary: Boolean = false, f: () -> Unit) =
            actions.addView(Ui.pill(a, t, primary, f), LinearLayout.LayoutParams(0, -2, 1f).apply { rightMargin = dp(a, 8f) })
        action("New preset", true) {
            // Start from the defaults for the current mode, then edit everything.
            val base = Presets.builtIns.first { it.mode == s.mode && it.id.startsWith("default") }
            val fresh = base.copy(id = Presets.newId(), name = "My preset", subtitle = "Custom", builtIn = false, tips = "")
            edit(a, s, fresh, refresh, isNew = true)   // saved only when the user taps Save
        }
        action("Save current setup") { saveCurrent(a, s, refresh) }
        action("Export (copy)") {
            clip(a).setPrimaryClip(ClipData.newPlainText("Virtual Steering presets", Presets.export(s)))
            toast(a, "Your presets and edits are on the clipboard.")
        }
        action("Community") { CommunityDialogs.show(a, s) { refresh() } }
        action("Import (paste)") {
            val n = Presets.import(s, clip(a).primaryClip?.getItemAt(0)?.text?.toString() ?: "")
            toast(a, if (n < 0) "The clipboard has no Virtual Steering presets." else "Imported $n preset(s).")
            if (n > 0) refresh()
        }
        col.addView(actions)
        col.addView(Ui.text(a, "Applying a preset changes the controls' feel, rumble and buttons for the current profile. " +
            "Game presets are starting points: edit them freely, Restore default brings the original back.", 12f, Ui.TEXT_DIM)
            .apply { setPadding(0, dp(a, 10f), 0, 0) })

        // Only the presets for the mode picked on the main screen: car = driving games, plane = flying, shooter = shooters.
        val games = Presets.games(s).filter { it.mode == s.mode }
        section(a, col, when (s.mode) { Protocol.MODE_PLANE -> "FLYING GAMES"; Protocol.MODE_SHOOTER -> "SHOOTING GAMES"; else -> "DRIVING GAMES" })
        grid(a, col, games, s, onApplied, refresh, dialog)
        if (s.mode == Protocol.MODE_SHOOTER) col.addView(Ui.text(a, "Valorant and Counter-Strike 2 don't accept controllers on PC, " +
            "so they can't be played this way.", 12f, Ui.TEXT_DIM))
        col.addView(Ui.text(a, "Looking for other games? Pick Car, Plane or Shooter on the main screen first.", 12f, Ui.TEXT_DIM)
            .apply { setPadding(0, dp(a, 4f), 0, 0) })
        val mine = Presets.user(s).filter { it.mode == s.mode }
        section(a, col, "MY PRESETS")
        if (mine.isEmpty()) col.addView(Ui.text(a, "Nothing saved yet. Set things up the way you like, then tap Save current setup.", 13f, Ui.TEXT_DIM))
        else grid(a, col, mine, s, onApplied, refresh, dialog)
        return scroll
    }

    private fun section(a: Activity, col: LinearLayout, t: String) = col.addView(Ui.text(a, t, 12f, Ui.TEXT_DIM, bold = true).apply {
        letterSpacing = 0.15f; setPadding(0, dp(a, 22f), 0, dp(a, 8f))
    })

    private fun grid(a: Activity, col: LinearLayout, list: List<Preset>, s: Settings, onApplied: () -> Unit, refresh: () -> Unit, dialog: Dialog) {
        var row: LinearLayout? = null
        val partialFrom = if (list.size % 3 == 0) list.size else list.size - list.size % 3
        list.forEachIndexed { i, p ->
            if (i % 3 == 0) { row = LinearLayout(a).apply { orientation = LinearLayout.HORIZONTAL }; col.addView(row) }
            // A row that is not full has 1 px spacers: MATCH_PARENT would collapse the cards to that height.
            val h = if (i >= partialFrom) ViewGroup.LayoutParams.WRAP_CONTENT else ViewGroup.LayoutParams.MATCH_PARENT
            row!!.addView(card(a, p, s) { details(a, s, p, onApplied, refresh, dialog) },
                LinearLayout.LayoutParams(0, h, 1f).apply { setMargins(0, 0, dp(a, 8f), dp(a, 8f)) })
        }
        // keep the last row's cards the same width
        val rest = (3 - list.size % 3) % 3
        repeat(rest) { row?.addView(android.view.View(a), LinearLayout.LayoutParams(0, 1, 1f).apply { rightMargin = dp(a, 8f) }) }
    }

    private fun card(a: Activity, p: Preset, s: Settings, onClick: () -> Unit) = LinearLayout(a).apply {
        orientation = LinearLayout.VERTICAL
        val pd = dp(a, 12f)
        setPadding(pd, pd, pd, pd)
        val isActive = s.activePreset == p.name
        background = Ui.box(a, if (isActive) Ui.SELECTED_FILL else Ui.CARD, if (isActive) Ui.TEAL else Ui.CARD_STROKE, if (isActive) 1.5f else 1f)
        val top = LinearLayout(a).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL }
        top.addView(IconView(a, when (p.mode) { Protocol.MODE_PLANE -> "plane"; Protocol.MODE_SHOOTER -> "shooter"; else -> "car" }), LinearLayout.LayoutParams(dp(a, 26f), dp(a, 26f)).apply { rightMargin = dp(a, 10f) })
        top.addView(Ui.text(a, p.name, 15f, Ui.TEXT, bold = true), LinearLayout.LayoutParams(0, -2, 1f))
        val badge = when {
            isActive -> "ACTIVE" to Ui.GAS
            p.builtIn && Presets.isEdited(s, p.id) -> "EDITED" to Ui.WARN
            else -> null
        }
        badge?.let { (t, c) -> top.addView(Ui.text(a, t, 10f, c, bold = true).apply { letterSpacing = 0.1f }) }
        addView(top)
        addView(Ui.text(a, p.subtitle, 12f, Ui.ACCENT).apply { setPadding(0, dp(a, 6f), 0, 0) })
        addView(Ui.text(a, p.summary(), 11f, Ui.TEXT_DIM).apply { setPadding(0, dp(a, 4f), 0, 0) })
        isClickable = true
        setOnClickListener { onClick() }
        Ui.pressable(this)
    }

    private fun details(a: Activity, s: Settings, p: Preset, onApplied: () -> Unit, refresh: () -> Unit, menu: Dialog) {
        val text = StringBuilder()
        text.append(p.subtitle).append("\n\n").append(p.summary())
        text.append(if (p.mode == Protocol.MODE_SHOOTER) "\nAim acceleration ${(p.expo * 100).roundToInt()}% · rumble ${(p.rumbleStrength * 100).roundToInt()}%"
                    else "\nSmoothing ${(p.smoothing * 100).roundToInt()}% · soft center ${(p.expo * 100).roundToInt()}% · rumble ${(p.rumbleStrength * 100).roundToInt()}%")
        text.append("\n\nButtons\n")
        val defs = Layouts.buttons(p.mode)
        for (b in p.buttons.filter { it.shown }) {
            val name = b.label.ifEmpty { defs.firstOrNull { it.id == b.id }?.label ?: b.id }
            text.append("  $name  →  ${Dialogs.xboxName(b.bit)}\n")
        }
        if (p.tips.isNotEmpty()) text.append("\nIn the game\n").append(p.tips)
        val d = AlertDialog.Builder(a).setTitle(p.name).setMessage(text)
            .setPositiveButton("Apply") { _, _ ->
                Presets.apply(s, p)
                toast(a, "${p.name} applied")
                menu.dismiss()
                onApplied()
            }
            .setNeutralButton("Edit") { _, _ -> edit(a, s, p, refresh) }
        if (p.builtIn && Presets.isEdited(s, p.id)) d.setNegativeButton("Restore default") { _, _ -> Presets.restoreDefault(s, p.id); refresh() }
        else if (!p.builtIn) d.setNegativeButton("Delete") { _, _ ->
            AlertDialog.Builder(a).setMessage("Delete \"${p.name}\"? This can't be undone.")
                .setPositiveButton("Delete") { _, _ -> Presets.delete(s, p.id); refresh() }.setNegativeButton("Cancel", null).show()
        }
        d.show()
    }

    private fun saveCurrent(a: Activity, s: Settings, refresh: () -> Unit) {
        val name = EditText(a).apply { hint = "Name, e.g. \"Drift setup\""; isSingleLine = true }
        AlertDialog.Builder(a).setTitle("Save current setup").setView(LinearLayout(a).apply { setPadding(48, 16, 48, 0); addView(name, -1, -2) })
            .setPositiveButton("Save") { _, _ ->
                val n = name.text.toString().trim().ifEmpty { "My preset" }
                Presets.save(s, Presets.capture(s, Presets.newId(), n, when (s.mode) { Protocol.MODE_PLANE -> "My plane setup"; Protocol.MODE_SHOOTER -> "My shooter setup"; else -> "My car setup" }))
                s.activePreset = n
                refresh()
            }.setNegativeButton("Cancel", null).show()
    }

    /** Edit every value of a preset. Built-ins keep their name; their edit is stored separately. */
    private fun edit(a: Activity, s: Settings, p: Preset, refresh: () -> Unit, isNew: Boolean = false) {
        val col = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(48, 16, 48, 16) }
        var name = p.name; var subtitle = p.subtitle; var mode = p.mode
        var tilt = p.tiltRange; var touch = p.touchRange; var pitch = p.pitchRange
        var dz = p.deadzone; var expo = p.expo; var curve = p.curveType; var smooth = p.smoothing
        var drift = p.driftComp; var invert = p.invertPitch; var rumble = p.rumbleStrength; var tips = p.tips
        var aimSens = p.aimSens; var aimBoost = p.aimBoost
        var wPrev = p.wheelPrev; var wNext = p.wheelNext; var wPage = p.wheelPage
        val buttons = Layouts.buttons(p.mode).map { def ->
            val pb = p.buttons.firstOrNull { it.id == def.id }
            arrayOf<Any>(def, pb?.shown ?: def.shownByDefault, pb?.label?.ifEmpty { def.label } ?: def.label, pb?.bit ?: def.bit)
        }

        fun field(label: String, value: String, set: (String) -> Unit) {
            col.addView(TextView(a).apply { text = label; textSize = 13f; alpha = 0.7f; setPadding(0, 16, 0, 0) })
            col.addView(EditText(a).apply {
                setText(value); isSingleLine = true
                addTextChangedListener(object : android.text.TextWatcher {
                    override fun afterTextChanged(e: android.text.Editable?) { set(e.toString()) }
                    override fun beforeTextChanged(t: CharSequence?, st: Int, c: Int, af: Int) {}
                    override fun onTextChanged(t: CharSequence?, st: Int, b4: Int, c: Int) {}
                })
            })
        }
        fun slider(label: String, min: Int, max: Int, value: Int, unit: String, set: (Int) -> Unit) {
            val t = TextView(a).apply { textSize = 15f; setPadding(0, 16, 0, 0) }
            fun show(v: Int) { t.text = "$label: $v$unit" }
            show(value); col.addView(t)
            col.addView(SeekBar(a).apply {
                this.max = max - min; progress = value.coerceIn(min, max) - min
                setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                    override fun onProgressChanged(sb: SeekBar, v: Int, fromUser: Boolean) { show(v + min); if (fromUser) set(v + min) }
                    override fun onStartTrackingTouch(sb: SeekBar) {}
                    override fun onStopTrackingTouch(sb: SeekBar) {}
                })
            })
        }

        if (!p.builtIn) {
            field("Name", name) { name = it }
            field("Description", subtitle) { subtitle = it }
        }
        val plane = mode == Protocol.MODE_PLANE
        val gun = mode == Protocol.MODE_SHOOTER
        if (gun) {
            slider("Aim speed", 30, 400, (aimSens * 100).roundToInt(), "%") { aimSens = it / 100f }
            slider("Aim boost (beats the game's dead zone)", 0, 30, (aimBoost * 100).roundToInt(), "%") { aimBoost = it / 100f }
            fun wheelKey(label: String, value: Int, set: (Int) -> Unit) = col.addView(LinearLayout(a).apply {
                orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL
                addView(TextView(a).apply { text = label; textSize = 15f }, LinearLayout.LayoutParams(0, -2, 1f))
                addView(Dialogs.bitSpinner(a, value, withNone = true, onPick = set))
            })
            wheelKey("Weapon wheel: previous item", wPrev) { wPrev = it }
            wheelKey("Weapon wheel: next item", wNext) { wNext = it }
            wheelKey("Weapon wheel: next page", wPage) { wPage = it }
            slider("Aim acceleration", 0, 100, (expo * 100).roundToInt(), "%") { expo = it / 100f }
            slider("Move stick dead zone", 0, 20, (dz * 100).roundToInt(), "%") { dz = it / 100f }
            col.addView(CheckBox(a).apply { text = "Invert look up/down"; isChecked = invert; setOnCheckedChangeListener { _, c -> invert = c } })
        } else if (plane) {
            slider("Bank for full roll", 15, 90, tilt.roundToInt(), "°") { tilt = it.toFloat() }
            slider("Tilt for full pitch", 10, 60, pitch.roundToInt(), "°") { pitch = it.toFloat() }
            col.addView(CheckBox(a).apply { text = "Invert pitch"; isChecked = invert; setOnCheckedChangeListener { _, c -> invert = c } })
        } else {
            slider("Tilt steering: turn for full lock, each way", 30, 180, tilt.roundToInt(), "°") { tilt = it.toFloat() }
            slider("Touch wheel: turn for full lock, each way", 90, 540, touch.roundToInt(), "°") { touch = it.toFloat() }
        }
        if (!gun) {
            slider("Dead zone", 0, 20, (dz * 100).roundToInt(), "%") { dz = it / 100f }
            slider("Soft center / aggressiveness", 0, 100, (expo * 100).roundToInt(), "%") { expo = it / 100f }
            col.addView(TextView(a).apply { text = "Response curve"; textSize = 15f; setPadding(0, 16, 0, 0) })
            col.addView(RadioGroup(a).apply {
                orientation = LinearLayout.HORIZONTAL
                listOf("Soft center", "Linear", "Aggressive").forEachIndexed { i, n -> addView(RadioButton(a).apply { text = n; id = 300 + i; isChecked = curve == i }) }
                setOnCheckedChangeListener { _, id -> curve = id - 300 }
            })
            slider("Tilt smoothing", 0, 100, (smooth * 100).roundToInt(), "%") { smooth = it / 100f }
            col.addView(CheckBox(a).apply { text = "Drift compensation"; isChecked = drift; setOnCheckedChangeListener { _, c -> drift = c } })
        }
        slider("Rumble strength", 20, 150, (rumble * 100).roundToInt(), "%") { rumble = it / 100f }

        col.addView(TextView(a).apply { text = "Buttons: show, name, controller button it sends"; textSize = 15f; setPadding(0, 24, 0, 4) })
        for (row in buttons) {
            val r = LinearLayout(a).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL }
            r.addView(CheckBox(a).apply { isChecked = row[1] as Boolean; setOnCheckedChangeListener { _, c -> row[1] = c } })
            r.addView(EditText(a).apply {
                setText(row[2] as String); isSingleLine = true
                addTextChangedListener(object : android.text.TextWatcher {
                    override fun afterTextChanged(e: android.text.Editable?) { row[2] = e.toString() }
                    override fun beforeTextChanged(t: CharSequence?, st: Int, c: Int, af: Int) {}
                    override fun onTextChanged(t: CharSequence?, st: Int, b4: Int, c: Int) {}
                })
            }, LinearLayout.LayoutParams(0, -2, 1f))
            r.addView(Dialogs.bitSpinner(a, row[3] as Int) { row[3] = it })
            col.addView(r)
        }
        col.addView(TextView(a).apply { text = "Notes / in-game settings"; textSize = 13f; alpha = 0.7f; setPadding(0, 16, 0, 0) })
        col.addView(EditText(a).apply {
            setText(tips); minLines = 3
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_MULTI_LINE
            addTextChangedListener(object : android.text.TextWatcher {
                override fun afterTextChanged(e: android.text.Editable?) { tips = e.toString() }
                override fun beforeTextChanged(t: CharSequence?, st: Int, c: Int, af: Int) {}
                override fun onTextChanged(t: CharSequence?, st: Int, b4: Int, c: Int) {}
            })
        })

        AlertDialog.Builder(a).setTitle(if (isNew) "New preset" else if (p.builtIn) "Edit ${p.name}" else "Edit preset")
            .setView(ScrollView(a).apply { addView(col) })
            .setPositiveButton("Save") { _, _ ->
                val bs = buttons.map { r -> val def = r[0] as ButtonDef; PresetButton(def.id, r[1] as Boolean, (r[2] as String).trim(), r[3] as Int) }
                Presets.save(s, p.copy(name = name.trim().ifEmpty { p.name }, subtitle = subtitle, mode = mode, tiltRange = tilt, touchRange = touch,
                    pitchRange = pitch, deadzone = dz, expo = expo, curveType = curve, smoothing = smooth, driftComp = drift,
                    invertPitch = invert, rumbleStrength = rumble, buttons = bs, tips = tips, aimSens = aimSens, aimBoost = aimBoost,
                    wheelPrev = wPrev, wheelNext = wNext, wheelPage = wPage))
                toast(a, "Saved. Apply it to use the changes.")
                refresh()
            }
            .setNegativeButton("Cancel", null).show()
    }

    private fun clip(a: Activity) = a.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
    private fun toast(a: Activity, t: String) = Toast.makeText(a, t, Toast.LENGTH_SHORT).show()
}
