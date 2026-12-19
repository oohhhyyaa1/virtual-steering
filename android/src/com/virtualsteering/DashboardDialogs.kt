package com.virtualsteering

import android.app.Activity
import android.app.AlertDialog
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.text.InputType
import android.widget.ArrayAdapter
import android.widget.Button
import android.widget.CheckBox
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.SeekBar
import android.widget.Spinner
import android.widget.TextView
import android.widget.Toast
import kotlin.math.roundToInt

/** Dialogs of the dashboard builder: choose / create / manage dashboards, add a widget, configure a widget. */
object DashboardDialogs {
    private fun col(a: Activity) = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(48, 24, 48, 0) }
    private fun scroll(v: LinearLayout) = ScrollView(v.context).apply { addView(v) }
    private fun toast(a: Activity, s: String) = Toast.makeText(a, s, Toast.LENGTH_LONG).show()

    /** Pick which dashboard to show; also the way to create and manage them. */
    fun choose(a: Activity, repo: DashboardRepository, currentId: String, profileId: String, onPick: (String) -> Unit, onChanged: () -> Unit) {
        val items = ArrayList<Pair<String, String>>()
        items += DashboardRepository.FACTORY_ID to "Original dashboard"
        items += repo.list()
        val labels = items.map { (id, name) ->
            val tags = listOfNotNull(if (id == currentId) "showing" else null, if (id == repo.defaultId()) "default" else null,
                if (repo.idFor(profileId) == id && repo.idFor(profileId) != repo.defaultId()) "this game" else null)
            name + if (tags.isNotEmpty()) "   (" + tags.joinToString(", ") + ")" else ""
        }.toTypedArray()
        AlertDialog.Builder(a).setTitle("Dashboards")
            .setItems(labels) { _, i -> onPick(items[i].first) }
            .setPositiveButton("New…") { _, _ -> create(a, repo, onPick, onChanged) }
            .setNeutralButton("Manage…") { _, _ -> manage(a, repo, currentId, profileId, onPick, onChanged) }
            .setNegativeButton("Close", null).show()
    }

    fun create(a: Activity, repo: DashboardRepository, onPick: (String) -> Unit, onChanged: () -> Unit) {
        val t = DashboardTemplates.all
        AlertDialog.Builder(a).setTitle("Start from")
            .setItems(t.map { it.title + ": " + it.description }.toTypedArray()) { _, i ->
                val name = EditText(a).apply { setSingleLine(); setText(t[i].title); selectAll() }
                AlertDialog.Builder(a).setTitle("Name").setView(name).setPositiveButton("Create") { _, _ ->
                    val d = repo.create(t[i].id, name.text.toString())
                    if (d == null) toast(a, "You already have ${DashboardLimits.MAX_DASHBOARDS} dashboards. Delete one first.")
                    else { onChanged(); onPick(d.id) }
                }.setNegativeButton("Cancel", null).show()
            }.setNegativeButton("Cancel", null).show()
    }

    private fun manage(a: Activity, repo: DashboardRepository, currentId: String, profileId: String, onPick: (String) -> Unit, onChanged: () -> Unit) {
        val custom = currentId != DashboardRepository.FACTORY_ID
        val acts = ArrayList<Pair<String, () -> Unit>>()
        acts += (if (custom) "Make a copy of this dashboard" else "Customize: start from a copy of the original") to {
            repo.duplicate(currentId)?.let { onChanged(); onPick(it.id) } ?: toast(a, "Too many dashboards")
        }
        if (custom) {
            acts += "Rename…" to {
                val n = EditText(a).apply { setSingleLine(); setText(repo.load(currentId)?.name ?: ""); selectAll() }
                AlertDialog.Builder(a).setTitle("Rename").setView(n).setPositiveButton("Save") { _, _ -> repo.rename(currentId, n.text.toString()); onChanged(); onPick(currentId) }.setNegativeButton("Cancel", null).show()
            }
            acts += "Delete this dashboard…" to {
                AlertDialog.Builder(a).setTitle("Delete \"${repo.load(currentId)?.name}\"?").setMessage("This cannot be undone. The original dashboard stays.")
                    .setPositiveButton("Delete") { _, _ -> repo.delete(currentId); onChanged(); onPick(DashboardRepository.FACTORY_ID) }.setNegativeButton("Cancel", null).show()
            }
            acts += "Copy to clipboard (share)" to {
                repo.export(currentId)?.let { (a.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager).setPrimaryClip(ClipData.newPlainText("Virtual Steering dashboard", it)); toast(a, "Copied") }
            }
        }
        acts += "Use this one as my default" to { repo.setDefault(currentId); onChanged(); toast(a, "Default dashboard set") }
        acts += "Use this one for the current game profile" to { repo.setForProfile(profileId, currentId); onChanged(); toast(a, "Saved for this game") }
        acts += "Import from clipboard" to {
            val cm = a.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
            val text = cm.primaryClip?.takeIf { it.itemCount > 0 }?.getItemAt(0)?.text?.toString() ?: ""
            val r = repo.import(text)
            if (r.dashboard == null) toast(a, "Not a dashboard: ${r.error}")
            else { onChanged(); toast(a, "Imported \"${r.dashboard.name}\"" + if (r.warnings.isNotEmpty()) " (${r.warnings.size} widget(s) skipped)" else ""); onPick(r.dashboard.id) }
        }
        AlertDialog.Builder(a).setTitle("Manage dashboards").setItems(acts.map { it.first }.toTypedArray()) { _, i -> acts[i].second() }.setNegativeButton("Close", null).show()
    }

    // ---------------- widgets ----------------
    private fun fieldsFor(type: WType): List<TField> = TelemetryFields.all.filter { f -> when (type) {
        WType.DIGITAL -> true
        WType.GAUGE -> f.kind == FieldKind.NUMBER || f.kind == FieldKind.PERCENT
        WType.BAR -> f.kind == FieldKind.NUMBER || f.kind == FieldKind.PERCENT
        WType.GEAR -> f.id == "gear" || f.id == "gear_down"
        WType.SHIFT -> f.id == "rpm"
        WType.INDICATOR -> f.kind == FieldKind.FLAG
        WType.TYRES -> f.id == "tyreFL"
    } }

    fun addWidget(a: Activity, settings: Settings, onPick: (Widget) -> Unit) {
        val types = WType.values()
        AlertDialog.Builder(a).setTitle("Add a widget").setItems(types.map { it.label }.toTypedArray()) { _, ti ->
            val type = types[ti]
            val fields = fieldsFor(type)
            fun make(f: TField): Widget {
                val big = type == WType.GAUGE
                return Widget("", type, f.id, "", 0.3f, 0.3f, if (big) 0.3f else if (type == WType.SHIFT) 0.5f else 0.22f, if (big) 0.45f else if (type == WType.SHIFT) 0.06f else 0.2f,
                    min = f.defaultMin, max = f.defaultMax, unit = TelemetryFields.defaultUnit(f, settings.mph), showLabel = type != WType.SHIFT,
                    background = type != WType.SHIFT, border = type != WType.SHIFT)
            }
            if (fields.size == 1) { onPick(make(fields[0])); return@setItems }
            AlertDialog.Builder(a).setTitle("Show which value?").setItems(fields.map { it.label + if (it.group == FieldGroup.FLIGHT) "  (flight simulator)" else "" }.toTypedArray()) { _, fi -> onPick(make(fields[fi])) }
                .setNegativeButton("Cancel", null).show()
        }.setNegativeButton("Cancel", null).show()
    }

    fun configure(a: Activity, w: Widget, onDone: (Widget) -> Unit) {
        val c = col(a)
        fun heading(s: String) = c.addView(TextView(a).apply { text = s; textSize = 13f; alpha = 0.7f; setPadding(0, 18, 0, 4) })
        fun num(v: Float?, hint: String) = EditText(a).apply { this.hint = hint; setSingleLine(); inputType = InputType.TYPE_CLASS_NUMBER or InputType.TYPE_NUMBER_FLAG_DECIMAL or InputType.TYPE_NUMBER_FLAG_SIGNED; if (v != null) setText(if (v == Math.rint(v.toDouble()).toFloat()) v.toInt().toString() else v.toString()) }
        heading("VALUE")
        val fields = fieldsFor(w.type).ifEmpty { listOfNotNull(TelemetryFields.get(w.field)) }
        val fieldSp = Spinner(a).apply { adapter = ArrayAdapter(a, android.R.layout.simple_spinner_dropdown_item, fields.map { it.label + if (it.group == FieldGroup.FLIGHT) " (flight simulator)" else "" }); setSelection(fields.indexOfFirst { it.id == w.field }.coerceAtLeast(0)) }
        c.addView(fieldSp)
        heading("LABEL (empty = automatic)")
        val label = EditText(a).apply { setSingleLine(); setText(w.label); filters = arrayOf(android.text.InputFilter.LengthFilter(DashboardLimits.MAX_LABEL)) }
        c.addView(label)
        val f0 = TelemetryFields.get(w.field)
        var unitSp: Spinner? = null
        val units = f0?.let { TelemetryFields.unitsFor(it) } ?: emptyList()
        if (units.isNotEmpty()) {
            heading("UNIT")
            unitSp = Spinner(a).apply { adapter = ArrayAdapter(a, android.R.layout.simple_spinner_dropdown_item, units.map { u -> TelemetryFields.unitLabel(f0!!, u) }); setSelection(units.indexOf(w.unit).coerceAtLeast(0)) }
            c.addView(unitSp)
        }
        heading("DECIMALS")
        val dec = Spinner(a).apply { adapter = ArrayAdapter(a, android.R.layout.simple_spinner_dropdown_item, listOf("0", "1", "2", "3")); setSelection(w.decimals.coerceIn(0, 3)) }
        c.addView(dec)
        val range = w.type == WType.GAUGE || w.type == WType.BAR
        val minE = num(w.min, "min"); val maxE = num(w.max, "max")
        if (range) { heading("RANGE (display units)"); c.addView(minE); c.addView(maxE) }
        heading("WARN WHEN ABOVE / BELOW (red; empty = never)")
        val wa = num(w.warnAbove, "above"); val wb = num(w.warnBelow, "below")
        c.addView(wa); c.addView(wb)
        heading("APPEARANCE")
        val showLabel = CheckBox(a).apply { text = "Show the label"; isChecked = w.showLabel }
        val bgc = CheckBox(a).apply { text = "Background"; isChecked = w.background }
        val brd = CheckBox(a).apply { text = "Border"; isChecked = w.border }
        c.addView(showLabel); c.addView(bgc); c.addView(brd)
        val sizeText = TextView(a).apply { textSize = 14f }
        val size = SeekBar(a).apply { max = 25; progress = ((w.fontScale - 0.5f) * 10f).roundToInt().coerceIn(0, 25) }
        fun scaleOf() = 0.5f + size.progress / 10f
        sizeText.text = "Text size: ${(scaleOf() * 100).roundToInt()}%"
        size.setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
            override fun onProgressChanged(sb: SeekBar, p: Int, u: Boolean) { sizeText.text = "Text size: ${(scaleOf() * 100).roundToInt()}%" }
            override fun onStartTrackingTouch(sb: SeekBar) {}; override fun onStopTrackingTouch(sb: SeekBar) {}
        })
        c.addView(sizeText); c.addView(size)
        AlertDialog.Builder(a).setTitle(w.type.label + " settings").setView(scroll(c)).setPositiveButton("Apply") { _, _ ->
            val fld = fields.getOrNull(fieldSp.selectedItemPosition) ?: f0
            val u = unitSp?.let { units.getOrNull(it.selectedItemPosition) } ?: if (fld != null && fld.id != w.field) TelemetryFields.defaultUnit(fld) else w.unit
            fun n(e: EditText) = e.text.toString().toFloatOrNull()?.takeIf { it.isFinite() }
            onDone(w.copy(field = fld?.id ?: w.field, label = label.text.toString().trim(), unit = u, decimals = dec.selectedItemPosition,
                min = if (range) (n(minE) ?: w.min) else w.min, max = if (range) (n(maxE) ?: w.max) else w.max,
                warnAbove = n(wa), warnBelow = n(wb), clearWarnAbove = n(wa) == null, clearWarnBelow = n(wb) == null,
                showLabel = showLabel.isChecked, background = bgc.isChecked, border = brd.isChecked, fontScale = scaleOf()))
        }.setNegativeButton("Cancel", null).show()
    }
}
