package com.virtualsteering

import android.app.Activity
import android.app.AlertDialog
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import org.json.JSONObject
import java.io.ByteArrayOutputStream
import java.net.HttpURLConnection
import java.net.URL

/**
 * Browse, preview, install, update and remove community presets (rules and validation: CommunityPresets.kt). The only network access is a
 * small read of this project's own catalogue and the preset files it lists, on a background thread, only when the user opens this screen.
 * Nothing is installed or applied without a tap, and offline the last catalogue is shown (local presets never need the network).
 */
object CommunityDialogs {
    private fun fetch(url: String, maxBytes: Int): String {
        require(CommunityPresets.urlAllowed(url)) { "address not allowed" }
        val c = URL(url).openConnection() as HttpURLConnection
        try {
            c.connectTimeout = 6000; c.readTimeout = 8000; c.instanceFollowRedirects = false          // a redirect could leave the allowed repository
            c.setRequestProperty("User-Agent", "VirtualSteering")
            if (c.responseCode != 200) throw java.io.IOException("HTTP ${c.responseCode}")
            val out = ByteArrayOutputStream(); val buf = ByteArray(4096)
            c.inputStream.use { ins -> while (true) { val n = ins.read(buf); if (n < 0) break; out.write(buf, 0, n); if (out.size() > maxBytes) throw java.io.IOException("too large") } }
            return out.toString("UTF-8")
        } finally { c.disconnect() }
    }

    private fun modeName(m: Int) = when (m) { Protocol.MODE_PLANE -> "Plane"; Protocol.MODE_SHOOTER -> "Shooter"; else -> "Car" }

    fun show(a: Activity, s: Settings, onChanged: () -> Unit) {
        val col = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; setPadding(40, 20, 40, 20) }
        val note = TextView(a).apply { text = "Loading the catalogue..." }
        col.addView(note)
        val dlg = AlertDialog.Builder(a).setTitle("Community presets").setView(ScrollView(a).apply { addView(col) }).setPositiveButton("Close", null).show()
        Thread {
            var offline = false
            val raw = try { fetch(CommunityPresets.CATALOGUE_URL, CommunityPresets.MAX_CATALOGUE_BYTES).also { s.communityCatalogue = it } }
                      catch (_: Exception) { offline = true; s.communityCatalogue }
            val cat = if (raw.isEmpty()) null else CommunityPresets.parseCatalogue(raw, V2.APP_VERSION)
            a.runOnUiThread {
                if (!dlg.isShowing) return@runOnUiThread
                col.removeAllViews()
                if (cat == null) { col.addView(TextView(a).apply { text = "Could not reach the catalogue and no earlier copy is saved. Your own presets work without it." }); return@runOnUiThread }
                if (cat.error != null) { col.addView(TextView(a).apply { text = cat.error }); return@runOnUiThread }
                if (offline) col.addView(TextView(a).apply { text = "Offline: showing the catalogue saved earlier. Installing needs the network."; alpha = 0.8f })
                col.addView(TextView(a).apply { text = "Presets shared by other people, from this project's repository. Look at what a preset does before you install it. An installed preset is a normal local preset: you can edit or delete it, and nothing is applied until you apply it yourself."; setPadding(0, 8, 0, 16); alpha = 0.8f })
                if (cat.entries.isEmpty()) col.addView(TextView(a).apply { text = "No community presets have been published yet. Anyone can add one: see presets/README.md in the project on GitHub." })
                val installed = CommunityInstalled(s.communityInstalled)
                for (e in cat.entries) {
                    val have = installed.get(e.id)
                    val status = when { !e.compatible -> "needs app ${e.minAppVersion} or newer"; have == null -> ""; have.version < e.version -> "installed, update available"; else -> "installed" }
                    col.addView(TextView(a).apply {
                        text = "${e.name}\\n${modeName(e.mode)}${if (e.game.isNotEmpty()) " · " + e.game else ""} · by ${e.creator} · version ${e.version}${if (status.isNotEmpty()) " · $status" else ""}"
                        textSize = 15f; setPadding(0, 18, 0, 18); setOnClickListener { preview(a, s, e, installed, onChanged) }
                    })
                }
                if (cat.rejected.isNotEmpty()) col.addView(TextView(a).apply { text = "${cat.rejected.size} catalogue entries were skipped because they were not valid."; alpha = 0.6f; setPadding(0, 16, 0, 0) })
            }
        }.apply { name = "community-catalogue"; isDaemon = true; start() }
    }

    private fun preview(a: Activity, s: Settings, e: CommunityPresets.Entry, installed: CommunityInstalled, onChanged: () -> Unit) {
        Toast.makeText(a, "Loading ${e.name}...", Toast.LENGTH_SHORT).show()
        Thread {
            val res = try { CommunityPresets.checkPreset(fetch(e.url, CommunityPresets.MAX_PRESET_BYTES), e.mode) } catch (ex: Exception) { CommunityPresets.CheckResult(null, "Could not download it (${ex.message ?: "network error"})") }
            a.runOnUiThread {
                val ok = res.ok
                if (ok == null) { AlertDialog.Builder(a).setTitle(e.name).setMessage("This preset was not installed: ${res.error}.").setPositiveButton("OK", null).show(); return@runOnUiThread }
                val have = installed.get(e.id)
                val b = AlertDialog.Builder(a).setTitle(e.name)
                    .setMessage(buildString {
                        append(modeName(e.mode)).append(if (e.game.isNotEmpty()) " · ${e.game}" else "").append("\\nBy ${e.creator} · version ${e.version}\\n")
                        append(if (e.verified) "Checked by the project maintainer.\\n" else "Not checked by the project maintainer: it comes from the community.\\n")
                        if (e.description.isNotEmpty()) append("\\n${e.description}\\n")
                        append("\\nSettings: ${ok.summary}")
                        append("\\nButtons shown: ${if (ok.shownButtons.isEmpty()) "(as the defaults)" else ok.shownButtons.joinToString(", ")}")
                        if (ok.tips.isNotEmpty()) append("\\n\\nNotes from the author:\\n${ok.tips}")
                        if (ok.ignoredKeys.isNotEmpty()) append("\\n\\n${ok.ignoredKeys.size} unknown setting(s) in the file were ignored.")
                    })
                    .setNegativeButton("Close", null)
                if (!e.compatible) b.setMessage("This preset needs app version ${e.minAppVersion} or newer.")
                else {
                    b.setPositiveButton(if (have == null) "Install" else if (have.version < e.version) "Update" else "Reinstall") { _, _ ->
                        val p = Preset.fromJson(JSONObject(ok.json)).copy(id = have?.localId ?: Presets.newId(), builtIn = false, subtitle = "Community · by ${e.creator}")
                        Presets.save(s, p)
                        installed.put(e.id, p.id, e.version); s.communityInstalled = installed.toJson()
                        Toast.makeText(a, "Installed. Apply it from the preset list.", Toast.LENGTH_LONG).show(); onChanged()
                    }
                    if (have != null) b.setNeutralButton("Remove") { _, _ ->
                        Presets.delete(s, have.localId); installed.remove(e.id); s.communityInstalled = installed.toJson()
                        Toast.makeText(a, "Removed.", Toast.LENGTH_SHORT).show(); onChanged()
                    }
                }
                b.show()
            }
        }.apply { name = "community-preset"; isDaemon = true; start() }
    }
}
